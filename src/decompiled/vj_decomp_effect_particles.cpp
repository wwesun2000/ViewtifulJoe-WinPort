#include "vj_decomp_effect_particles.hpp"

#include <cmath>

namespace vj::decompiled {

namespace {

constexpr float kPi = 3.14159265358979323846f;

float clamp_f(float v, float lo, float hi) noexcept {
    if (v < lo) {
        return lo;
    }
    if (v > hi) {
        return hi;
    }
    return v;
}

} // namespace

std::string_view comic_effect_kind_to_string(ComicEffectKind kind) noexcept {
    switch (kind) {
        case ComicEffectKind::HenshinBurst:    return "HenshinBurst";
        case ComicEffectKind::ZoomSpotlight:   return "ZoomSpotlight";
        case ComicEffectKind::MachAfterimage:  return "MachAfterimage";
        case ComicEffectKind::ImpactStarburst: return "ImpactStarburst";
        case ComicEffectKind::HalftoneDots:    return "HalftoneDots";
    }
    return "HenshinBurst";
}

LifetimeCurveSample evaluate_lifetime_curve(ComicEffectKind kind, float normalized_t) noexcept {
    const float t = clamp_f(normalized_t, 0.0f, 1.0f);
    LifetimeCurveSample sample{};

    switch (kind) {
        case ComicEffectKind::HenshinBurst: {
            if (t < 0.20f) {
                const float u = t / 0.20f;
                sample.scale_multiplier = 0.50f + 0.95f * u;
                sample.alpha = 1.0f;
            } else {
                const float u = (t - 0.20f) / 0.80f;
                sample.scale_multiplier = 1.45f - 0.25f * u;
                sample.alpha = clamp_f(1.0f - u * u, 0.0f, 1.0f);
            }
            break;
        }
        case ComicEffectKind::ZoomSpotlight: {
            sample.scale_multiplier = 1.20f - 0.25f * t;
            sample.alpha = clamp_f(std::sin(t * kPi), 0.0f, 1.0f);
            break;
        }
        case ComicEffectKind::MachAfterimage: {
            sample.scale_multiplier = 1.00f - 0.15f * t;
            sample.alpha = clamp_f(0.85f * (1.0f - t), 0.0f, 1.0f);
            break;
        }
        case ComicEffectKind::ImpactStarburst: {
            if (t < 0.15f) {
                const float u = t / 0.15f;
                sample.scale_multiplier = 0.60f + 1.00f * u;
                sample.alpha = 1.0f;
            } else {
                const float u = (t - 0.15f) / 0.85f;
                sample.scale_multiplier = 1.60f - 0.50f * u;
                sample.alpha = clamp_f(1.0f - u, 0.0f, 1.0f);
            }
            break;
        }
        case ComicEffectKind::HalftoneDots: {
            sample.scale_multiplier = 0.50f + 0.80f * t;
            sample.alpha = clamp_f(0.90f * (1.0f - t), 0.0f, 1.0f);
            break;
        }
    }
    return sample;
}

ProjectedParticleNdc project_particle_to_ndc(
    const ComicParticle& particle,
    float aspect_ratio,
    float hd_scale_factor) noexcept {
    ProjectedParticleNdc out{};
    out.sequence_id = particle.sequence_id;
    out.kind = particle.kind;
    out.rotation_deg = particle.rotation_deg;
    out.rgba_color = particle.rgba_color;

    const float safe_aspect = (aspect_ratio > 0.5f) ? aspect_ratio : (4.0f / 3.0f);
    const float safe_hd = clamp_f(hd_scale_factor, 0.25f, 8.0f);
    const float norm_t = (particle.lifetime_sec > 1e-5f) ? (particle.age_sec / particle.lifetime_sec) : 1.0f;
    const LifetimeCurveSample curve = evaluate_lifetime_curve(particle.kind, norm_t);
    out.alpha = curve.alpha;

    // Symmetric ortho bounds around [0..640] x [0..480] (matching ngc::compute_symmetric_ortho_bounds)
    const float expanded_w = kVirtualCanvasHeight * safe_aspect;
    const float pad_x = (expanded_w - kVirtualCanvasWidth) * 0.5f;
    const float ortho_left = -pad_x;
    const float ortho_right = kVirtualCanvasWidth + pad_x;

    const float raw_ndc_x = ((particle.virtual_x - ortho_left) / (ortho_right - ortho_left)) * 2.0f - 1.0f;
    const float raw_ndc_y = 1.0f - (particle.virtual_y / kVirtualCanvasHeight) * 2.0f;

    // Preserve unstretched circular/square particle proportions across 4:3, 16:9, 21:9 and HD scaling
    const float scaled_radius_px = particle.base_radius_px * curve.scale_multiplier * safe_hd;
    float half_h = clamp_f((scaled_radius_px / kVirtualCanvasHeight) * 2.0f, 0.0f, 1.0f);
    float half_w = clamp_f(half_h / safe_aspect, 0.0f, 1.0f);

    float cx = raw_ndc_x;
    float cy = raw_ndc_y;
    bool clamped = false;

    const float min_cx = -1.0f + half_w;
    const float max_cx = 1.0f - half_w;
    if (cx < min_cx) {
        cx = min_cx;
        clamped = true;
    } else if (cx > max_cx) {
        cx = max_cx;
        clamped = true;
    }

    const float min_cy = -1.0f + half_h;
    const float max_cy = 1.0f - half_h;
    if (cy < min_cy) {
        cy = min_cy;
        clamped = true;
    } else if (cy > max_cy) {
        cy = max_cy;
        clamped = true;
    }

    out.ndc_center_x = cx;
    out.ndc_center_y = cy;
    out.ndc_half_w = half_w;
    out.ndc_half_h = half_h;
    out.clamped_to_viewport = clamped;
    return out;
}

ComicParticlePool::ComicParticlePool(size_t capacity)
    : slots_(capacity == 0u ? 1u : capacity) {}

void ComicParticlePool::clear() noexcept {
    for (auto& p : slots_) {
        p = ComicParticle{};
    }
    write_cursor_ = 0u;
    total_spawned_ = 0u;
    wrap_overwrite_count_ = 0u;
}

uint32_t ComicParticlePool::spawn(const ComicParticleSpawnDesc& desc) noexcept {
    ComicParticle& slot = slots_[write_cursor_];
    if (slot.active) {
        ++wrap_overwrite_count_;
    }

    slot.active = true;
    slot.sequence_id = next_sequence_id_++;
    slot.kind = desc.kind;
    slot.virtual_x = desc.virtual_x;
    slot.virtual_y = desc.virtual_y;
    slot.velocity_x = desc.velocity_x;
    slot.velocity_y = desc.velocity_y;
    slot.base_radius_px = (desc.base_radius_px > 1.0f) ? desc.base_radius_px : 1.0f;
    slot.rotation_deg = desc.rotation_deg;
    slot.angular_velocity_deg = desc.angular_velocity_deg;
    slot.age_sec = 0.0f;
    slot.lifetime_sec = (desc.lifetime_sec > 1e-3f) ? desc.lifetime_sec : 0.1f;
    slot.rgba_color = desc.rgba_color;

    ++total_spawned_;
    write_cursor_ = (write_cursor_ + 1u) % slots_.size();
    return slot.sequence_id;
}

uint32_t ComicParticlePool::spawn_henshin_burst(float virtual_x, float virtual_y, uint32_t ring_count) noexcept {
    const uint32_t count = (ring_count == 0u) ? 1u : ring_count;
    uint32_t spawned = 0u;

    ComicParticleSpawnDesc center{};
    center.kind = ComicEffectKind::HenshinBurst;
    center.virtual_x = virtual_x;
    center.virtual_y = virtual_y;
    center.base_radius_px = 48.0f;
    center.lifetime_sec = 0.45f;
    center.rgba_color = kComicColorHeroRed;
    (void)spawn(center);
    ++spawned;

    for (uint32_t i = 0u; i < count; ++i) {
        const float angle = (2.0f * kPi * static_cast<float>(i)) / static_cast<float>(count);
        ComicParticleSpawnDesc ray{};
        ray.kind = (i % 2u == 0u) ? ComicEffectKind::ImpactStarburst : ComicEffectKind::HalftoneDots;
        ray.virtual_x = virtual_x;
        ray.virtual_y = virtual_y;
        ray.velocity_x = std::cos(angle) * 140.0f;
        ray.velocity_y = std::sin(angle) * 140.0f;
        ray.base_radius_px = 20.0f;
        ray.rotation_deg = angle * (180.0f / kPi);
        ray.angular_velocity_deg = 90.0f;
        ray.lifetime_sec = 0.35f;
        ray.rgba_color = (i % 2u == 0u) ? kComicColorVfxGold : kComicColorAlertYellow;
        (void)spawn(ray);
        ++spawned;
    }
    return spawned;
}

void ComicParticlePool::step(float dt_sec) noexcept {
    if (dt_sec <= 0.0f) {
        return;
    }
    for (auto& p : slots_) {
        if (!p.active) {
            continue;
        }
        p.age_sec += dt_sec;
        if (p.age_sec >= p.lifetime_sec) {
            p.active = false;
            continue;
        }
        p.virtual_x += p.velocity_x * dt_sec;
        p.virtual_y += p.velocity_y * dt_sec;
        p.rotation_deg += p.angular_velocity_deg * dt_sec;
    }
}

void ComicParticlePool::build_projected_quads(
    float aspect_ratio,
    std::vector<ProjectedParticleNdc>& out_quads,
    float hd_scale_factor) const {
    out_quads.clear();
    out_quads.reserve(slots_.size());
    for (const auto& p : slots_) {
        if (!p.active) {
            continue;
        }
        out_quads.push_back(project_particle_to_ndc(p, aspect_ratio, hd_scale_factor));
    }
}

size_t ComicParticlePool::active_count() const noexcept {
    size_t count = 0u;
    for (const auto& p : slots_) {
        if (p.active) {
            ++count;
        }
    }
    return count;
}

} // namespace vj::decompiled
