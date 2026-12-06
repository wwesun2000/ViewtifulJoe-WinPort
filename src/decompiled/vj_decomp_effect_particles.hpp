#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace vj::decompiled {

inline constexpr size_t kDefaultComicParticleCapacity = 128u;
inline constexpr float kVirtualCanvasWidth  = 640.0f;
inline constexpr float kVirtualCanvasHeight = 480.0f;

// Comic-book palette tokens matching vj_l10n.hpp aesthetic
inline constexpr uint32_t kComicColorHeroRed     = 0xE62117FFu;
inline constexpr uint32_t kComicColorVfxGold     = 0xFFD21EFFu;
inline constexpr uint32_t kComicColorAlertYellow = 0xFFE94AFFu;
inline constexpr uint32_t kComicColorSystemCyan  = 0x4CE8FFFFu;
inline constexpr uint32_t kComicColorInkBlack    = 0x101014FFu;

enum class ComicEffectKind : uint8_t {
    HenshinBurst    = 0u,
    ZoomSpotlight   = 1u,
    MachAfterimage  = 2u,
    ImpactStarburst = 3u,
    HalftoneDots    = 4u
};

struct LifetimeCurveSample {
    float scale_multiplier = 1.0f;
    float alpha = 1.0f;
};

struct ComicParticleSpawnDesc {
    ComicEffectKind kind = ComicEffectKind::HenshinBurst;
    float virtual_x = 320.0f;
    float virtual_y = 240.0f;
    float velocity_x = 0.0f;
    float velocity_y = 0.0f;
    float base_radius_px = 32.0f;
    float rotation_deg = 0.0f;
    float angular_velocity_deg = 0.0f;
    float lifetime_sec = 0.5f;
    uint32_t rgba_color = kComicColorVfxGold;
};

struct ComicParticle {
    bool active = false;
    uint32_t sequence_id = 0u;
    ComicEffectKind kind = ComicEffectKind::HenshinBurst;
    float virtual_x = 0.0f;
    float virtual_y = 0.0f;
    float velocity_x = 0.0f;
    float velocity_y = 0.0f;
    float base_radius_px = 16.0f;
    float rotation_deg = 0.0f;
    float angular_velocity_deg = 0.0f;
    float age_sec = 0.0f;
    float lifetime_sec = 0.5f;
    uint32_t rgba_color = kComicColorVfxGold;
};

struct ProjectedParticleNdc {
    uint32_t sequence_id = 0u;
    ComicEffectKind kind = ComicEffectKind::HenshinBurst;
    float ndc_center_x = 0.0f;
    float ndc_center_y = 0.0f;
    float ndc_half_w = 0.0f;
    float ndc_half_h = 0.0f;
    float rotation_deg = 0.0f;
    float alpha = 1.0f;
    uint32_t rgba_color = kComicColorVfxGold;
    bool clamped_to_viewport = false;
};

[[nodiscard]] std::string_view comic_effect_kind_to_string(ComicEffectKind kind) noexcept;
[[nodiscard]] LifetimeCurveSample evaluate_lifetime_curve(ComicEffectKind kind, float normalized_t) noexcept;
[[nodiscard]] ProjectedParticleNdc project_particle_to_ndc(
    const ComicParticle& particle,
    float aspect_ratio,
    float hd_scale_factor = 1.0f) noexcept;

class ComicParticlePool {
public:
    explicit ComicParticlePool(size_t capacity = kDefaultComicParticleCapacity);

    void clear() noexcept;
    [[nodiscard]] uint32_t spawn(const ComicParticleSpawnDesc& desc) noexcept;
    [[nodiscard]] uint32_t spawn_henshin_burst(float virtual_x, float virtual_y, uint32_t ring_count = 6u) noexcept;
    void step(float dt_sec) noexcept;

    void build_projected_quads(
        float aspect_ratio,
        std::vector<ProjectedParticleNdc>& out_quads,
        float hd_scale_factor = 1.0f) const;

    [[nodiscard]] size_t capacity() const noexcept { return slots_.size(); }
    [[nodiscard]] size_t active_count() const noexcept;
    [[nodiscard]] uint32_t total_spawned() const noexcept { return total_spawned_; }
    [[nodiscard]] uint32_t wrap_overwrite_count() const noexcept { return wrap_overwrite_count_; }

private:
    std::vector<ComicParticle> slots_;
    size_t write_cursor_ = 0u;
    uint32_t next_sequence_id_ = 1u;
    uint32_t total_spawned_ = 0u;
    uint32_t wrap_overwrite_count_ = 0u;
};

} // namespace vj::decompiled
