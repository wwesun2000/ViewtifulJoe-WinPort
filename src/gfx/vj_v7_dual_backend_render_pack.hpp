#pragma once

#include "vj_gx_types.hpp"
#include "vj_v3_film_grain_widescreen.hpp"
#include "vj_v6_widescreen_camera_guard.hpp"
#include "vj_v6_active_vfx_compositor.hpp"
#include "vj_v6_toon_ramp_parity_verifier.hpp"

#include <array>
#include <cstdint>
#include <string>

namespace vj {

struct VjV7DualBackendRenderConfig {
    bool shadow_mode = true;
    uint32_t render_width = 1920u;
    uint32_t render_height = 1080u;
    float native_aspect = kVjV6NativeAspect4x3;
    float target_aspect = kVjV6Aspect16x9;
    float camera_parity_epsilon = 1e-5f;
    float vfx_uniform_epsilon = 1e-5f;
    float toon_channel_epsilon = 1e-4f;
    VjV3ClassifierConfig classifier_cfg{};
};

// Strictly POD-aligned (zero embedded alignas(16) members -> zero MSVC C4324 warnings).
struct VjV7DualBackendFrameInput {
    uint64_t frame_index = 0ull;
    float dt_seconds = 1.0f / 60.0f;
    uint32_t vfx_bitmask = 0u;
    float camera_fovy_deg = 50.0f;
    float z_near = 1.0f;
    float z_far = 10000.0f;
    const GXFrameData* vulkan_frame = nullptr;
    const GXFrameData* d3d11_frame = nullptr;
    VjV6ToonRampInput toon_in{};
    std::array<float, kVjV6ToonRampWidth> ramp_lut_u{};
    VjV6RgbaF32 d3d11_toon_sample{};
    VjV6RgbaF32 vulkan_toon_sample{};
    VjV6Env0ReplaceInput env0_in{};
    VjV6RgbaF32 d3d11_env0_sample{};
    VjV6RgbaF32 vulkan_env0_sample{};
    VjV6Cmode0ZmodeInput d3d11_cmode{};
    VjV6Cmode0ZmodeInput vulkan_cmode{};
    VjV6EfbCopyRegion d3d11_efb{};
    VjV6EfbCopyRegion vulkan_efb{};
};

struct VjV7DualBackendFrameReport {
    uint64_t frame_index = 0ull;
    bool shadow_mode_active = true;
    bool overall_parity_passed = true;
    bool camera_parity_passed = true;
    bool vfx_uniform_parity_passed = true;
    bool ortho_batch_parity_passed = true;
    bool toon_invariants_passed = true;
    bool zero_pillar_seams_verified = true;
    bool rule3_hud_preserved = true;
    float hor_plus_scale = 1.0f;
    float camera_max_error = 0.0f;
    float vfx_max_uniform_diff = 0.0f;
    float toon_max_channel_error = 0.0f;
    uint32_t ortho_batches_compared = 0u;
    uint32_t film_grain_batches_mitigated = 0u;
    uint32_t hud_safe_zone_batches = 0u;
    VjV6VfxPriorityMode active_vfx_priority = VjV6VfxPriorityMode::None;
    std::array<float, 24> flat_vfx_uniforms{};
    std::string summary;
};

class VjV7DualBackendRenderPack {
public:
    explicit VjV7DualBackendRenderPack(const VjV7DualBackendRenderConfig& config = VjV7DualBackendRenderConfig{}) noexcept;

    [[nodiscard]] const VjV7DualBackendRenderConfig& config() const noexcept { return config_; }
    [[nodiscard]] bool is_shadow_mode() const noexcept { return config_.shadow_mode; }
    void configure(const VjV7DualBackendRenderConfig& config) noexcept;
    void reset() noexcept;

    [[nodiscard]] VjV7DualBackendFrameReport evaluate_dual_backend_frame(const VjV7DualBackendFrameInput& input);

    [[nodiscard]] std::string export_report_json(const VjV7DualBackendFrameReport& report) const;

private:
    static std::array<float, 24> flatten_uniforms(const VjV6ActiveVfxUniforms& u) noexcept;

    VjV7DualBackendRenderConfig config_{};
    VjV6WidescreenCameraGuard camera_guard_{};
    VjV6ActiveVfxCompositor vk_compositor_{};
    VjV6ActiveVfxCompositor d3d_compositor_{};
    VjV3FilmGrainClassifier classifier_{};
};

} // namespace vj
