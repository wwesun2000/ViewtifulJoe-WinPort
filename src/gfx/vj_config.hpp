#pragma once

#include "ngc_game_adapter.hpp"
#include <cstdint>
#include <string>

namespace vj {

using AspectRatioMode = ngc::AspectRatioMode;

enum class WindowMode : int {
    Windowed             = 0,
    BorderlessFullscreen = 1,
    ExclusiveFullscreen  = 2
};

enum class GraphicsBackend : int {
    Direct3D11 = 0,
    OpenGL46   = 1,
    Vulkan13   = 2
};

enum class AntiAliasingMode : int {
    Off     = 0,
    MSAA_2x = 2,
    MSAA_4x = 4,
    MSAA_8x = 8,
    FXAA    = 16
};

enum class GameLanguage : int {
    Japanese          = 0,
    English           = 1,
    German            = 2,
    French            = 3,
    Spanish           = 4,
    Italian           = 5,
    SimplifiedChinese = 6
};

enum class XboxInputSource : int {
    None      = 0,
    BtnA      = 1,
    BtnB      = 2,
    BtnX      = 3,
    BtnY      = 4,
    BtnLB     = 5,
    BtnRB     = 6,
    TriggerLT = 7,
    TriggerRT = 8,
    BtnBack   = 9,
    BtnStart  = 10,
    BtnGuide  = 11,
    BtnLStick = 12,
    BtnRStick = 13,
    DpadUp    = 14,
    DpadDown  = 15,
    DpadLeft  = 16,
    DpadRight = 17
};

enum class GuideActionTarget : int {
    Disabled = 0,
    GcStart  = 1,
    GcZ      = 2,
    GcY      = 3,
    GcX      = 4,
    GcL      = 5,
    GcR      = 6,
    GcA      = 7,
    GcB      = 8
};

struct RuntimeConfig {
    static constexpr uint32_t kMinEfbScale      = 1u;
    static constexpr uint32_t kMaxEfbScale      = 6u;
    static constexpr uint32_t kMinRenderWidth   = 320u;
    static constexpr uint32_t kMaxRenderWidth   = 7680u;
    static constexpr uint32_t kMinRenderHeight  = 240u;
    static constexpr uint32_t kMaxRenderHeight  = 4320u;
    static constexpr uint32_t kMinAnisoFilter   = 1u;
    static constexpr uint32_t kMaxAnisoFilter   = 16u;

    // ISO & Runtime Mode
    std::string      runtime_mode           = "live";
    std::string      iso_path               = "";
    std::string      locale_overlay_path    = "assets/locales/zh_CN.json";
    std::string      save_dir               = "saves";

    // 3D Graphics & Display Settings (1x native EFB preset supported alongside 2x..6x)
    GraphicsBackend  backend                = GraphicsBackend::Vulkan13;
    uint32_t         render_width           = 1920u;
    uint32_t         render_height          = 1080u;
    uint32_t         internal_scale_factor  = 2u; // 1 = native 480p EFB, 2..6 = upscaled EFB
    WindowMode       window_mode            = WindowMode::BorderlessFullscreen;
    AntiAliasingMode msaa_mode              = AntiAliasingMode::Off;
    bool             enable_fxaa            = true;
    uint32_t         anisotropic_filtering  = 16u;
    AspectRatioMode  aspect_ratio           = AspectRatioMode::Widescreen_16_9;
    bool             remove_cinesco_bars    = true;
    bool             disable_copy_deflicker = true;
    bool             vsync                  = true;
    float            brightness             = 1.0f; // 0.50 .. 2.00
    bool             limit_fps_60           = true; // 59.94 Hz QPC frame limiter

    // Audio & Localization Settings
    float            audio_volume           = 1.0f;
    bool             audio_muted            = false;
    GameLanguage     language               = GameLanguage::SimplifiedChinese;
    bool             enable_hd_chinese_font = true;

    // Controller (XInput) Settings
    bool             enable_xinput          = true;
    int              controller_index       = 0;
    int              control_scheme_preset  = 0;
    float            left_stick_deadzone    = 0.15f;
    float            right_stick_deadzone   = 0.15f;
    float            trigger_threshold      = 0.35f;
    bool             enable_vibration       = true;
    float            vibration_strength     = 1.0f;

    // Button Mappings
    int              bind_gc_a              = static_cast<int>(XboxInputSource::BtnA);
    int              bind_gc_b              = static_cast<int>(XboxInputSource::BtnB);
    int              bind_gc_x              = static_cast<int>(XboxInputSource::BtnX);
    int              bind_gc_y              = static_cast<int>(XboxInputSource::BtnY);
    int              bind_gc_l              = static_cast<int>(XboxInputSource::TriggerLT);
    int              bind_gc_r              = static_cast<int>(XboxInputSource::TriggerRT);
    int              bind_gc_z              = static_cast<int>(XboxInputSource::BtnRB);
    int              bind_gc_start          = static_cast<int>(XboxInputSource::BtnStart);
    int              bind_guide_target      = static_cast<int>(GuideActionTarget::GcStart);

    // Launcher & Optional Enhancement Toggles
    bool             skip_launcher_gui      = false;
    bool             cheat_god_mode         = false;
    bool             cheat_infinite_energy  = false;
    bool             cheat_infinite_credits = false;
    bool             cheat_unlock_all       = false;

    // Rotating Debug Log Settings
    std::string      log_dir                = "logs";
    std::string      log_level              = "info";
    uint32_t         log_max_file_mb        = 4u;
    uint32_t         log_max_total_mb       = 16u;
    uint32_t         log_max_files          = 12u;

    // Normalizes & clamps all numeric/enum parameters to valid hardware-safe bounds
    void sanitize() noexcept;

    static uint32_t         sanitize_internal_scale(int raw) noexcept;
    static AntiAliasingMode sanitize_msaa_mode(int raw) noexcept;
    static uint32_t         sanitize_anisotropic_filtering(int raw) noexcept;
    static AspectRatioMode  sanitize_aspect_ratio(int raw) noexcept;
    static GraphicsBackend  sanitize_backend(int raw) noexcept;
    static WindowMode       sanitize_window_mode(int raw) noexcept;
    static GameLanguage     sanitize_language(int raw) noexcept;

    void apply_control_preset(int preset_idx);
    static const char* xbox_input_source_label(int src);
    static const char* guide_action_label(int target);

    bool save_to_json(const std::string& path = "") const;
    static RuntimeConfig load_from_json(const std::string& path = "");
    static std::string resolve_config_path(const std::string& explicit_or_default_path = "config/vj_settings.json");
};

// High-precision QPC 59.94Hz NTSC frame pacer
class FramePacer {
public:
    static constexpr double kNtscHz = 60.0 / 1.001; // ~59.94005994 Hz

    explicit FramePacer(bool enabled = true, double target_hz = kNtscHz);
    ~FramePacer();

    FramePacer(const FramePacer&) = delete;
    FramePacer& operator=(const FramePacer&) = delete;

    void set_enabled(bool enabled);
    bool is_enabled() const noexcept { return enabled_; }
    void reset();
    void wait_for_next_frame();

    static uint64_t compute_next_step_us(
        uint64_t now_ticks,
        uint64_t& io_next_deadline_ticks,
        uint64_t qpc_freq,
        uint64_t frame_ticks
    ) noexcept;

private:
    double   target_hz_           = kNtscHz;
    uint64_t qpc_freq_            = 1000000ull;
    uint64_t frame_ticks_         = 16683ull;
    uint64_t next_deadline_ticks_ = 0ull;
    bool     enabled_             = false;
    bool     winmm_period_active_ = false;
};

} // namespace vj
