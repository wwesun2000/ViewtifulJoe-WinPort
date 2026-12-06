#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Display Gamma, Paper-White SDR/HDR10 Tonemap
// & Black-Ink Anchor Calibrator
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct HdrTone* identifiers to coexist cleanly with
// vj_config.hpp and vj_host_common.hpp.
// ============================================================================

#include <cstdint>
#include <string_view>

namespace vj::gfx {

enum class HdrToneOutputSpace : uint8_t {
    SdrSrgb     = 0u, // IEC 61966-2-1 sRGB [0..1]
    ScRgbLinear = 1u, // Linear scRGB (1.0 == 80 nits)
    Hdr10Pq     = 2u  // ST.2084 PQ [0..1] for 0..10000 nits
};

struct HdrToneRgb {
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
};

struct HdrToneCalibration {
    HdrToneOutputSpace requested_space    = HdrToneOutputSpace::SdrSrgb;
    bool               display_hdr_ready  = false;
    float              brightness_bias    = 0.0f;   // Clamped [-0.25 .. +0.25]
    float              gamma              = 2.2f;   // Clamped [1.6 .. 2.8]
    float              paper_white_nits   = 200.0f; // Clamped [80 .. 500]
    float              peak_display_nits  = 600.0f; // Clamped [200 .. 4000]
    float              black_ink_floor    = 0.08f;  // Toe protection for #101014 comic ink
};

struct HdrToneGpuUbo {
    float    brightness_bias   = 0.0f;
    float    inv_gamma         = 1.0f / 2.2f;
    float    paper_white_nits  = 200.0f;
    float    peak_display_nits = 600.0f;
    float    black_ink_floor   = 0.08f;
    uint32_t active_space      = 0u;
    uint32_t hdr_fallback_used = 0u;
    uint32_t reserved          = 0u;
};

static_assert(sizeof(HdrToneGpuUbo) == 32u, "HdrToneGpuUbo must be 32-byte aligned");

class VjDisplayHdrTonemap {
public:
    explicit VjDisplayHdrTonemap(const HdrToneCalibration& cal = HdrToneCalibration{}) noexcept;

    void set_calibration(const HdrToneCalibration& cal) noexcept;
    [[nodiscard]] const HdrToneCalibration& calibration() const noexcept { return cal_; }

    // Resolves effective output color space (falls back to SdrSrgb when display_hdr_ready is false).
    [[nodiscard]] HdrToneOutputSpace active_output_space() const noexcept;
    [[nodiscard]] bool is_hdr_fallback_active() const noexcept;

    // IEC 61966-2-1 sRGB <-> Linear helpers
    [[nodiscard]] static float srgb_to_linear(float c) noexcept;
    [[nodiscard]] static float linear_to_srgb(float c) noexcept;

    // SMPTE ST.2084 PQ OETF (nits in [0..10000] -> encoded [0..1])
    [[nodiscard]] static float nits_to_pq(float nits) noexcept;

    // Monotonic soft-knee highlight roll-off (linear value -> compressed below ceiling).
    [[nodiscard]] static float rolloff_highlight(float linear_val, float ceiling) noexcept;

    // Maps an sRGB input pixel through gamma/brightness + black-ink toe protection + tonemap.
    [[nodiscard]] HdrToneRgb map_srgb_pixel(const HdrToneRgb& srgb_in) const noexcept;

    [[nodiscard]] HdrToneGpuUbo pack_gpu_ubo() const noexcept;
    [[nodiscard]] static std::string_view space_to_string(HdrToneOutputSpace sp) noexcept;

private:
    float apply_ink_safe_brightness_gamma(float srgb_ch) const noexcept;

    HdrToneCalibration cal_{};
};

} // namespace vj::gfx
