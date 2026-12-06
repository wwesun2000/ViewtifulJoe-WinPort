#include "vj_v8_shader_uniform_bridge.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

namespace vj {

namespace {
constexpr float kPiF32 = 3.14159265358979323846f;
constexpr float kNativeAspect4x3 = 4.0f / 3.0f;
} // namespace

void VjV8ShaderUniformBridge::write_f32_le(
    std::array<uint8_t, kVjV8UniformBufferBytes>& dst,
    size_t float_index,
    float value
) noexcept {
    const float sanitized = std::isfinite(value) ? value : 0.0f;
    const uint32_t bits = std::bit_cast<uint32_t>(sanitized);
    const size_t base = float_index * 4u;
    dst[base + 0u] = static_cast<uint8_t>(bits & 0xFFu);
    dst[base + 1u] = static_cast<uint8_t>((bits >> 8u) & 0xFFu);
    dst[base + 2u] = static_cast<uint8_t>((bits >> 16u) & 0xFFu);
    dst[base + 3u] = static_cast<uint8_t>((bits >> 24u) & 0xFFu);
}

float VjV8ShaderUniformBridge::read_f32_le(
    const std::array<uint8_t, kVjV8UniformBufferBytes>& src,
    size_t float_index
) noexcept {
    const size_t base = float_index * 4u;
    const uint32_t bits =
        static_cast<uint32_t>(src[base + 0u]) |
        (static_cast<uint32_t>(src[base + 1u]) << 8u) |
        (static_cast<uint32_t>(src[base + 2u]) << 16u) |
        (static_cast<uint32_t>(src[base + 3u]) << 24u);
    return std::bit_cast<float>(bits);
}

uint32_t VjV8ShaderUniformBridge::compute_fnv1a(
    const std::array<uint8_t, kVjV8UniformBufferBytes>& data
) noexcept {
    uint32_t h = 2166136261u;
    for (uint8_t b : data) {
        h ^= static_cast<uint32_t>(b);
        h *= 16777619u;
    }
    return h;
}

std::array<float, 16> VjV8ShaderUniformBridge::make_identity_mtx44() noexcept {
    return {
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f
    };
}

std::array<float, 16> VjV8ShaderUniformBridge::make_hor_plus_perspective_mtx44(
    float fovy_deg,
    float target_aspect,
    float z_near,
    float z_far
) noexcept {
    const float clamped_fov = std::clamp(fovy_deg, 10.0f, 120.0f);
    const float clamped_aspect = std::max(0.5f, target_aspect);
    const float near_safe = std::max(0.01f, z_near);
    const float far_safe = std::max(near_safe + 1.0f, z_far);
    const float half_rad = (clamped_fov * 0.5f) * (kPiF32 / 180.0f);
    const float f = 1.0f / std::tan(half_rad);
    const float inv_depth = 1.0f / (near_safe - far_safe);

    std::array<float, 16> m{};
    m[0] = f / clamped_aspect;
    m[5] = f;
    m[10] = (far_safe + near_safe) * inv_depth;
    m[11] = (2.0f * far_safe * near_safe) * inv_depth;
    m[14] = -1.0f;
    m[15] = 0.0f;
    return m;
}

const std::array<VjV8UniformFieldLayout, 16>& VjV8ShaderUniformBridge::layout_table() noexcept {
    static constexpr std::array<VjV8UniformFieldLayout, 16> kTable{{
        {"proj_row0", 0u, 16u, 0u},
        {"proj_row1", 16u, 16u, 1u},
        {"proj_row2", 32u, 16u, 2u},
        {"proj_row3", 48u, 16u, 3u},
        {"view_row0", 64u, 16u, 4u},
        {"view_row1", 80u, 16u, 5u},
        {"view_row2", 96u, 16u, 6u},
        {"view_row3", 112u, 16u, 7u},
        {"camera_scalars", 128u, 16u, 8u},
        {"vfx_weights", 144u, 16u, 9u},
        {"vfx_film_letterbox", 160u, 16u, 10u},
        {"vfx_color_grade", 176u, 16u, 11u},
        {"toon_ramp_bands", 192u, 16u, 12u},
        {"toon_rim_light", 208u, 16u, 13u},
        {"toon_outline_rgba", 224u, 16u, 14u},
        {"flags_and_reserved", 240u, 16u, 15u}
    }};
    return kTable;
}

VjV8PackedUniformBuffer VjV8ShaderUniformBridge::pack_uniforms(
    const VjV8UniformFramePacket& packet,
    VjV8ShaderBackend backend
) noexcept {
    VjV8PackedUniformBuffer out{};
    out.backend = backend;

    // Registers 0..3: proj_mtx (16 floats)
    for (size_t i = 0u; i < 16u; ++i) {
        write_f32_le(out.bytes, i, packet.camera.proj_mtx[i]);
    }
    // Registers 4..7: view_mtx (16 floats)
    for (size_t i = 0u; i < 16u; ++i) {
        write_f32_le(out.bytes, 16u + i, packet.camera.view_mtx[i]);
    }
    // Register 8: camera scalars
    write_f32_le(out.bytes, 32u, packet.camera.fovy_deg);
    write_f32_le(out.bytes, 33u, packet.camera.native_aspect);
    write_f32_le(out.bytes, 34u, packet.camera.target_aspect);
    write_f32_le(out.bytes, 35u, packet.camera.hor_plus_scale);

    // Register 9: VFX weights + mask (encoded as float-exact low bits / normalized weight)
    write_f32_le(out.bytes, 36u, packet.vfx.slow_weight);
    write_f32_le(out.bytes, 37u, packet.vfx.mach_weight);
    write_f32_le(out.bytes, 38u, packet.vfx.zoom_weight);
    write_f32_le(out.bytes, 39u, static_cast<float>(packet.vfx.vfx_bitmask & 0xFFFFu));

    // Register 10: film grain + letterbox + time
    write_f32_le(out.bytes, 40u, packet.vfx.film_grain_intensity);
    write_f32_le(out.bytes, 41u, packet.vfx.film_grain_seed);
    write_f32_le(out.bytes, 42u, std::clamp(packet.vfx.letterbox_bar_ratio, 0.0f, 0.25f));
    write_f32_le(out.bytes, 43u, packet.vfx.time_sec);

    // Register 11: color grade
    write_f32_le(out.bytes, 44u, packet.vfx.sepia_amount);
    write_f32_le(out.bytes, 45u, packet.vfx.warmth_boost);
    write_f32_le(out.bytes, 46u, packet.vfx.saturation_scale);
    write_f32_le(out.bytes, 47u, 0.0f);

    // Register 12: GX_TG_SRTG toon ramp bands
    write_f32_le(out.bytes, 48u, packet.toon.srtg_u_bias);
    write_f32_le(out.bytes, 49u, packet.toon.srtg_v_coord);
    write_f32_le(out.bytes, 50u, packet.toon.cel_band_low);
    write_f32_le(out.bytes, 51u, packet.toon.cel_band_high);

    // Register 13: rim light dir + intensity (vec3 + float = exact 16-byte register)
    write_f32_le(out.bytes, 52u, packet.toon.rim_light_dir[0]);
    write_f32_le(out.bytes, 53u, packet.toon.rim_light_dir[1]);
    write_f32_le(out.bytes, 54u, packet.toon.rim_light_dir[2]);
    write_f32_le(out.bytes, 55u, packet.toon.rim_intensity);

    // Register 14: comic outline RGBA
    write_f32_le(out.bytes, 56u, packet.toon.outline_rgba[0]);
    write_f32_le(out.bytes, 57u, packet.toon.outline_rgba[1]);
    write_f32_le(out.bytes, 58u, packet.toon.outline_rgba[2]);
    write_f32_le(out.bytes, 59u, packet.toon.outline_rgba[3]);

    // Register 15: exact raw vfx_bitmask u32 + zeroed reserved slots (identical across backends)
    const uint32_t mask = packet.vfx.vfx_bitmask;
    out.bytes[240u] = static_cast<uint8_t>(mask & 0xFFu);
    out.bytes[241u] = static_cast<uint8_t>((mask >> 8u) & 0xFFu);
    out.bytes[242u] = static_cast<uint8_t>((mask >> 16u) & 0xFFu);
    out.bytes[243u] = static_cast<uint8_t>((mask >> 24u) & 0xFFu);
    for (size_t b = 244u; b < kVjV8UniformBufferBytes; ++b) {
        out.bytes[b] = 0u;
    }

    out.fnv1a_hash = compute_fnv1a(out.bytes);
    return out;
}

VjV8UniformParityReport VjV8ShaderUniformBridge::verify_backend_parity(
    const VjV8PackedUniformBuffer& d3d11_buf,
    const VjV8PackedUniformBuffer& vulkan_buf
) {
    VjV8UniformParityReport report{};
    report.d3d11_hash = d3d11_buf.fnv1a_hash;
    report.vulkan_hash = vulkan_buf.fnv1a_hash;
    report.alignment_16b_valid = (kVjV8UniformBufferBytes % 16u == 0u);

    const auto& table = layout_table();
    for (const auto& f : table) {
        if ((f.offset_bytes % 16u) != 0u || (f.size_bytes % 16u) != 0u) {
            report.alignment_16b_valid = false;
        }
    }

    bool first_recorded = false;
    for (size_t i = 0u; i < kVjV8UniformBufferBytes; ++i) {
        if (d3d11_buf.bytes[i] != vulkan_buf.bytes[i]) {
            if (!first_recorded) {
                report.first_mismatch_byte = i;
                first_recorded = true;
            }
            ++report.mismatch_count;
        }
    }

    for (size_t fi = 0u; fi < 60u; ++fi) {
        const float a = read_f32_le(d3d11_buf.bytes, fi);
        const float b = read_f32_le(vulkan_buf.bytes, fi);
        const float diff = std::fabs(a - b);
        if (diff > report.max_float_abs_diff) {
            report.max_float_abs_diff = diff;
        }
    }

    report.bit_exact_match = (report.mismatch_count == 0u) && report.alignment_16b_valid;
    report.summary = report.bit_exact_match
        ? "D3D11 HLSL cbuffer and Vulkan 1.3 std140 UBO are bit-exact (256B, 16x vec4)."
        : "Parity mismatch detected between D3D11 cbuffer and Vulkan std140 UBO.";
    return report;
}

VjV8ViewportBoundsReport VjV8ShaderUniformBridge::validate_viewport_bounds(
    uint32_t render_width,
    uint32_t render_height,
    VjV8AspectPreset preset,
    float letterbox_bar_ratio
) noexcept {
    VjV8ViewportBoundsReport out{};
    if (render_width == 0u || render_height == 0u) {
        return out;
    }

    float aspect = kNativeAspect4x3;
    if (preset == VjV8AspectPreset::Widescreen16x9) {
        aspect = 16.0f / 9.0f;
    } else if (preset == VjV8AspectPreset::Ultrawide21x9) {
        aspect = 21.0f / 9.0f;
    }

    const float clamped_lb = std::clamp(letterbox_bar_ratio, 0.0f, 0.25f);
    const float expanded_w = 480.0f * aspect;
    const float pad_x = (expanded_w - 640.0f) * 0.5f;

    out.target_aspect = aspect;
    out.hor_plus_scale = aspect / kNativeAspect4x3;
    out.ortho_left = -pad_x;
    out.ortho_right = 640.0f + pad_x;

    // Rule 3: 2D HUD remains strictly centered in 4:3 safe box regardless of 3D Hor+ expansion
    const float rw = static_cast<float>(render_width);
    const float rh = static_cast<float>(render_height);
    const float hud_w = rh * kNativeAspect4x3;
    out.hud_w = std::min(rw, hud_w);
    out.hud_h = rh;
    out.hud_x = (rw - out.hud_w) * 0.5f;
    out.hud_y = 0.0f;
    out.letterbox_top_px = rh * clamped_lb;
    out.letterbox_bottom_px = rh * clamped_lb;

    const bool symmetric_ortho = std::fabs((out.ortho_right - 640.0f) + out.ortho_left) < 1e-3f;
    out.rule3_hud_preserved = (out.hud_w <= rw + 1e-3f) && (out.hud_x >= -1e-3f);
    out.zero_pillar_seams = symmetric_ortho && (out.hor_plus_scale >= 1.0f - 1e-5f);
    out.valid = out.rule3_hud_preserved && out.zero_pillar_seams;
    return out;
}

} // namespace vj
