#include "runtime/vj_gx_xf_lighting_mtx.hpp"

#include <algorithm>
#include <cmath>

namespace vj::runtime {

namespace {

[[nodiscard]] float clamp01(float v) noexcept {
    return std::clamp<float>(v, 0.0f, 1.0f);
}

} // namespace

VjGxXfLightingMtx::VjGxXfLightingMtx() noexcept {
    reset();
}

void VjGxXfLightingMtx::reset() noexcept {
    for (auto& r : pos_mtx_) {
        r = {0.0f, 0.0f, 0.0f, 0.0f};
    }
    for (auto& r : nrm_mtx_) {
        r = {0.0f, 0.0f, 0.0f};
    }
    // Load identity into slot 0 for convenience
    pos_mtx_[0] = {1.0f, 0.0f, 0.0f, 0.0f};
    pos_mtx_[1] = {0.0f, 1.0f, 0.0f, 0.0f};
    pos_mtx_[2] = {0.0f, 0.0f, 1.0f, 0.0f};
    nrm_mtx_[0] = {1.0f, 0.0f, 0.0f};
    nrm_mtx_[1] = {0.0f, 1.0f, 0.0f};
    nrm_mtx_[2] = {0.0f, 0.0f, 1.0f};

    lights_.fill(GxXfLight{});
    channels_.fill(GxXfColorChannel{});
}

bool VjGxXfLightingMtx::write_pos_mtx_row(uint32_t row_idx, float x, float y, float z, float w) noexcept {
    if (row_idx >= kGxXfPosMtxRows) {
        return false;
    }
    pos_mtx_[row_idx] = {x, y, z, w};
    return true;
}

bool VjGxXfLightingMtx::load_pos_mtx_3x4(uint32_t base_row, const std::array<float, 12u>& m34) noexcept {
    if (base_row + 3u > kGxXfPosMtxRows) {
        return false;
    }
    for (uint32_t r = 0u; r < 3u; ++r) {
        pos_mtx_[base_row + r] = {
            m34[r * 4u + 0u],
            m34[r * 4u + 1u],
            m34[r * 4u + 2u],
            m34[r * 4u + 3u]
        };
    }
    return true;
}

std::array<float, 4u> VjGxXfLightingMtx::read_pos_mtx_row(uint32_t row_idx) const noexcept {
    if (row_idx >= kGxXfPosMtxRows) {
        return {0.0f, 0.0f, 0.0f, 0.0f};
    }
    return pos_mtx_[row_idx];
}

bool VjGxXfLightingMtx::write_nrm_mtx_row(uint32_t row_idx, float x, float y, float z) noexcept {
    if (row_idx >= kGxXfNrmMtxRows) {
        return false;
    }
    nrm_mtx_[row_idx] = {x, y, z};
    return true;
}

bool VjGxXfLightingMtx::load_nrm_mtx_3x3(uint32_t base_row, const std::array<float, 9u>& m33) noexcept {
    if (base_row + 3u > kGxXfNrmMtxRows) {
        return false;
    }
    for (uint32_t r = 0u; r < 3u; ++r) {
        nrm_mtx_[base_row + r] = {
            m33[r * 3u + 0u],
            m33[r * 3u + 1u],
            m33[r * 3u + 2u]
        };
    }
    return true;
}

std::array<float, 3u> VjGxXfLightingMtx::read_nrm_mtx_row(uint32_t row_idx) const noexcept {
    if (row_idx >= kGxXfNrmMtxRows) {
        return {0.0f, 0.0f, 0.0f};
    }
    return nrm_mtx_[row_idx];
}

bool VjGxXfLightingMtx::set_light(uint32_t light_idx, const GxXfLight& light) noexcept {
    if (light_idx >= kGxXfLightCount) {
        return false;
    }
    lights_[light_idx] = light;
    return true;
}

const GxXfLight& VjGxXfLightingMtx::light(uint32_t light_idx) const noexcept {
    return lights_[light_idx & 7u];
}

bool VjGxXfLightingMtx::set_channel(uint32_t chan_idx, const GxXfColorChannel& chan) noexcept {
    if (chan_idx >= kGxXfChannelCount) {
        return false;
    }
    channels_[chan_idx] = chan;
    return true;
}

const GxXfColorChannel& VjGxXfLightingMtx::channel(uint32_t chan_idx) const noexcept {
    return channels_[chan_idx & 1u];
}

float VjGxXfLightingMtx::dot_vec3(GxXfVec3 a, GxXfVec3 b) noexcept {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

GxXfVec3 VjGxXfLightingMtx::normalize_vec3(GxXfVec3 v) noexcept {
    const float len_sq = dot_vec3(v, v);
    if (len_sq <= 1e-12f) {
        return GxXfVec3{0.0f, 0.0f, 0.0f};
    }
    const float inv_len = 1.0f / std::sqrt(len_sq);
    return GxXfVec3{v.x * inv_len, v.y * inv_len, v.z * inv_len};
}

GxXfVec3 VjGxXfLightingMtx::transform_position(uint32_t base_row, GxXfVec3 pos) const noexcept {
    if (base_row + 3u > kGxXfPosMtxRows) {
        return pos;
    }
    const auto& r0 = pos_mtx_[base_row + 0u];
    const auto& r1 = pos_mtx_[base_row + 1u];
    const auto& r2 = pos_mtx_[base_row + 2u];
    return GxXfVec3{
        r0[0] * pos.x + r0[1] * pos.y + r0[2] * pos.z + r0[3],
        r1[0] * pos.x + r1[1] * pos.y + r1[2] * pos.z + r1[3],
        r2[0] * pos.x + r2[1] * pos.y + r2[2] * pos.z + r2[3]
    };
}

GxXfVec3 VjGxXfLightingMtx::transform_normal(
    uint32_t base_row,
    GxXfVec3 nrm,
    bool normalize_out
) const noexcept {
    if (base_row + 3u > kGxXfNrmMtxRows) {
        return normalize_out ? normalize_vec3(nrm) : nrm;
    }
    const auto& r0 = nrm_mtx_[base_row + 0u];
    const auto& r1 = nrm_mtx_[base_row + 1u];
    const auto& r2 = nrm_mtx_[base_row + 2u];
    const GxXfVec3 out{
        r0[0] * nrm.x + r0[1] * nrm.y + r0[2] * nrm.z,
        r1[0] * nrm.x + r1[1] * nrm.y + r1[2] * nrm.z,
        r2[0] * nrm.x + r2[1] * nrm.y + r2[2] * nrm.z
    };
    return normalize_out ? normalize_vec3(out) : out;
}

GxXfTangentBasis VjGxXfLightingMtx::transform_tangent_basis(
    uint32_t base_row,
    GxXfVec3 normal,
    GxXfVec3 tangent,
    GxXfVec3 binormal,
    bool normalize_out
) const noexcept {
    return GxXfTangentBasis{
        transform_normal(base_row, normal, normalize_out),
        transform_normal(base_row, tangent, normalize_out),
        transform_normal(base_row, binormal, normalize_out)
    };
}

GxXfColor4f VjGxXfLightingMtx::evaluate_channel_color(
    uint32_t chan_idx,
    GxXfVec3 view_pos,
    GxXfVec3 view_normal
) const noexcept {
    const auto& ch = channels_[chan_idx & 1u];
    if (!ch.lighting_enabled) {
        return ch.material;
    }

    const GxXfVec3 n = normalize_vec3(view_normal);
    float acc_r = ch.ambient.r;
    float acc_g = ch.ambient.g;
    float acc_b = ch.ambient.b;
    float acc_a = ch.ambient.a;

    for (uint32_t i = 0u; i < kGxXfLightCount; ++i) {
        if ((ch.light_mask & (uint8_t{1u} << i)) == 0u) {
            continue;
        }
        const auto& lt = lights_[i];
        const GxXfVec3 to_light{
            lt.position.x - view_pos.x,
            lt.position.y - view_pos.y,
            lt.position.z - view_pos.z
        };
        const float dist_sq = dot_vec3(to_light, to_light);
        const float dist = std::sqrt(dist_sq);
        const GxXfVec3 ldir = (dist > 1e-6f)
            ? GxXfVec3{to_light.x / dist, to_light.y / dist, to_light.z / dist}
            : GxXfVec3{0.0f, 0.0f, 1.0f};

        float diff = 1.0f;
        if (ch.diffuse_fn == GxXfDiffuseFn::Signed) {
            diff = dot_vec3(n, ldir);
        } else if (ch.diffuse_fn == GxXfDiffuseFn::Clamp) {
            diff = std::max<float>(0.0f, dot_vec3(n, ldir));
        }

        float attn = 1.0f;
        if (ch.attn_fn == GxXfAttnFn::Spot) {
            const float cos_angle = std::max<float>(0.0f, -dot_vec3(ldir, normalize_vec3(lt.direction)));
            const float ang_attn = std::max<float>(0.0f, lt.a0 + lt.a1 * cos_angle + lt.a2 * cos_angle * cos_angle);
            const float dist_denom = lt.k0 + lt.k1 * dist + lt.k2 * dist_sq;
            const float dist_attn = (dist_denom > 1e-6f) ? (1.0f / dist_denom) : 1.0f;
            attn = ang_attn * dist_attn;
        } else if (ch.attn_fn == GxXfAttnFn::Specular) {
            const float cos_h = std::max<float>(0.0f, dot_vec3(n, normalize_vec3(lt.direction)));
            const float ang_attn = std::max<float>(0.0f, lt.a0 + lt.a1 * cos_h + lt.a2 * cos_h * cos_h);
            const float spec_attn = std::max<float>(0.0f, lt.k0 + lt.k1 * cos_h + lt.k2 * cos_h * cos_h);
            attn = ang_attn * spec_attn;
        }

        const float factor = diff * attn;
        acc_r += lt.color.r * factor;
        acc_g += lt.color.g * factor;
        acc_b += lt.color.b * factor;
        acc_a += lt.color.a * factor;
    }

    return GxXfColor4f{
        clamp01(ch.material.r * clamp01(acc_r)),
        clamp01(ch.material.g * clamp01(acc_g)),
        clamp01(ch.material.b * clamp01(acc_b)),
        clamp01(ch.material.a * clamp01(acc_a))
    };
}

} // namespace vj::runtime
