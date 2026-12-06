#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace vj {

// Unified Dual-Backend Render & Subtitle Facade (VjV9).
// Strictly POD-aligned (zero embedded alignas(16) -> zero MSVC C4324 warnings), zero <windows.h>.

enum class VjV9GfxAspect : uint8_t {
    Native4x3 = 0u,
    Wide16x9 = 1u,
    Ultra21x9 = 2u
};

struct VjV9SubtitleOverlayInput {
    bool active = false;
    std::string utf8_text;
    uint32_t fg_rgba = 0xF8F8F8FFu;
    uint32_t bg_rgba = 0x101014D8u;
    float anchor_y_norm = 0.84f; // Bottom safe zone (zero center gameplay overlap)
};

struct VjV9RenderFrameInput {
    uint64_t frame_index = 0ull;
    uint32_t width = 1920u;
    uint32_t height = 1080u;
    VjV9GfxAspect aspect = VjV9GfxAspect::Wide16x9;
    float fovy_deg = 50.0f;
    uint32_t vfx_bitmask = 0u;
    bool film_grain_quad_present = false;
    float toon_ramp_d3d11_luma = 0.72f;
    float toon_ramp_vulkan_luma = 0.72f;
    VjV9SubtitleOverlayInput subtitle{};
};

struct VjV9RenderFrameOutput {
    uint64_t frame_index = 0ull;
    bool rule3_hud_centered_4x3 = false;
    bool zero_film_grain_seams = false;
    bool toon_ramp_parity_ok = false;
    bool uniform_parity_ok = false;
    bool subtitle_zero_center_overlap = true;
    bool overall_parity_passed = false;
    float hor_plus_scale = 1.0f;
    float hud_x = 0.0f;
    float hud_w = 640.0f;
    float subtitle_y_px = 0.0f;
    std::array<uint8_t, 64> vk_ubo_digest{};
    std::array<uint8_t, 64> d3d11_cbuf_digest{};
    std::string summary;
};

class VjV9FinalRenderFacade {
public:
    VjV9FinalRenderFacade() noexcept = default;

    [[nodiscard]] VjV9RenderFrameOutput evaluate_frame(const VjV9RenderFrameInput& input) const;
    [[nodiscard]] static float aspect_to_float(VjV9GfxAspect a) noexcept;

private:
    static std::array<uint8_t, 64> pack_compact_uniform_block(const VjV9RenderFrameInput& in, float hor_scale) noexcept;
};

} // namespace vj
