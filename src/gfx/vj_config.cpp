#include "vj_config.hpp"
#include "ngc_config_path.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <thread>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <mmsystem.h>
#include <immintrin.h>
#endif

namespace vj {

namespace {

bool find_json_value_start(const std::string& content, const std::string& key, size_t& out_pos) {
    const std::string needle = "\"" + key + "\"";
    size_t pos = 0u;
    while ((pos = content.find(needle, pos)) != std::string::npos) {
        size_t p = pos + needle.size();
        while (p < content.size() && (content[p] == ' ' || content[p] == '\t' || content[p] == '\r' || content[p] == '\n')) {
            ++p;
        }
        if (p < content.size() && content[p] == ':') {
            ++p;
            while (p < content.size() && (content[p] == ' ' || content[p] == '\t' || content[p] == '\r' || content[p] == '\n')) {
                ++p;
            }
            out_pos = p;
            return true;
        }
        pos += needle.size();
    }
    return false;
}

std::string extract_json_str(const std::string& content, const std::string& key, const std::string& def_val) {
    size_t p = 0u;
    if (!find_json_value_start(content, key, p) || p >= content.size() || content[p] != '"') {
        return def_val;
    }
    ++p;
    std::string out;
    while (p < content.size()) {
        const char c = content[p++];
        if (c == '"') {
            return out;
        }
        if (c == '\\' && p < content.size()) {
            const char esc = content[p++];
            switch (esc) {
                case '"':  out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/':  out.push_back('/'); break;
                case 'n':  out.push_back('\n'); break;
                case 'r':  out.push_back('\r'); break;
                case 't':  out.push_back('\t'); break;
                default:   out.push_back(esc); break;
            }
        } else {
            out.push_back(c);
        }
    }
    return def_val;
}

int extract_json_int(const std::string& content, const std::string& key, int def_val) {
    size_t p = 0u;
    if (!find_json_value_start(content, key, p) || p >= content.size()) {
        return def_val;
    }
    char* endp = nullptr;
    const long v = std::strtol(content.c_str() + p, &endp, 10);
    if (endp == content.c_str() + p) {
        return def_val;
    }
    return static_cast<int>(v);
}

float extract_json_float(const std::string& content, const std::string& key, float def_val) {
    size_t p = 0u;
    if (!find_json_value_start(content, key, p) || p >= content.size()) {
        return def_val;
    }
    char* endp = nullptr;
    const float v = std::strtof(content.c_str() + p, &endp);
    if (endp == content.c_str() + p || !std::isfinite(v)) {
        return def_val;
    }
    return v;
}

bool extract_json_bool(const std::string& content, const std::string& key, bool def_val) {
    size_t p = 0u;
    if (!find_json_value_start(content, key, p) || p >= content.size()) {
        return def_val;
    }
    if (content.compare(p, 4u, "true") == 0) {
        return true;
    }
    if (content.compare(p, 5u, "false") == 0) {
        return false;
    }
    return def_val;
}

std::string escape_json_str(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        if (c == '\\') {
            out.push_back('/');
        } else if (c == '"') {
            out += "\\\"";
        } else {
            out.push_back(c);
        }
    }
    return out;
}

float sanitize_finite_float(float v, float lo, float hi, float def_val) noexcept {
    if (!std::isfinite(v)) {
        return def_val;
    }
    return std::clamp(v, lo, hi);
}

uint64_t query_qpc_counter_now() noexcept {
#ifdef _WIN32
    LARGE_INTEGER li{};
    QueryPerformanceCounter(&li);
    return static_cast<uint64_t>((std::max)(0LL, li.QuadPart));
#else
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
#endif
}

uint64_t query_qpc_freq_hz() noexcept {
#ifdef _WIN32
    LARGE_INTEGER li{};
    QueryPerformanceFrequency(&li);
    return static_cast<uint64_t>((std::max)(1LL, li.QuadPart));
#else
    return 1000000ull;
#endif
}

} // namespace

uint32_t RuntimeConfig::sanitize_internal_scale(int raw) noexcept {
    return static_cast<uint32_t>(std::clamp(raw, static_cast<int>(kMinEfbScale), static_cast<int>(kMaxEfbScale)));
}

AntiAliasingMode RuntimeConfig::sanitize_msaa_mode(int raw) noexcept {
    if (raw <= 0) return AntiAliasingMode::Off;
    if (raw <= 2) return AntiAliasingMode::MSAA_2x;
    if (raw <= 4) return AntiAliasingMode::MSAA_4x;
    if (raw <= 15) return AntiAliasingMode::MSAA_8x;
    if (raw == 16) return AntiAliasingMode::FXAA;
    return AntiAliasingMode::Off;
}

uint32_t RuntimeConfig::sanitize_anisotropic_filtering(int raw) noexcept {
    if (raw <= 1) return 1u;
    if (raw <= 2) return 2u;
    if (raw <= 4) return 4u;
    if (raw <= 8) return 8u;
    return 16u;
}

AspectRatioMode RuntimeConfig::sanitize_aspect_ratio(int raw) noexcept {
    switch (raw) {
        case static_cast<int>(AspectRatioMode::Original_4_3):    return AspectRatioMode::Original_4_3;
        case static_cast<int>(AspectRatioMode::Widescreen_16_9): return AspectRatioMode::Widescreen_16_9;
        case static_cast<int>(AspectRatioMode::Ultrawide_21_9):  return AspectRatioMode::Ultrawide_21_9;
        default:                                                 return AspectRatioMode::Widescreen_16_9;
    }
}

GraphicsBackend RuntimeConfig::sanitize_backend(int raw) noexcept {
    switch (raw) {
        case static_cast<int>(GraphicsBackend::Direct3D11): return GraphicsBackend::Direct3D11;
        case static_cast<int>(GraphicsBackend::OpenGL46):   return GraphicsBackend::OpenGL46;
        case static_cast<int>(GraphicsBackend::Vulkan13):   return GraphicsBackend::Vulkan13;
        default:                                            return GraphicsBackend::Vulkan13;
    }
}

WindowMode RuntimeConfig::sanitize_window_mode(int raw) noexcept {
    switch (raw) {
        case static_cast<int>(WindowMode::Windowed):             return WindowMode::Windowed;
        case static_cast<int>(WindowMode::BorderlessFullscreen): return WindowMode::BorderlessFullscreen;
        case static_cast<int>(WindowMode::ExclusiveFullscreen):  return WindowMode::ExclusiveFullscreen;
        default:                                                 return WindowMode::BorderlessFullscreen;
    }
}

GameLanguage RuntimeConfig::sanitize_language(int raw) noexcept {
    if (raw < static_cast<int>(GameLanguage::Japanese) ||
        raw > static_cast<int>(GameLanguage::SimplifiedChinese)) {
        return GameLanguage::SimplifiedChinese;
    }
    return static_cast<GameLanguage>(raw);
}

void RuntimeConfig::sanitize() noexcept {
    backend               = sanitize_backend(static_cast<int>(backend));
    render_width          = std::clamp(render_width, kMinRenderWidth, kMaxRenderWidth);
    render_height         = std::clamp(render_height, kMinRenderHeight, kMaxRenderHeight);
    internal_scale_factor = sanitize_internal_scale(static_cast<int>(internal_scale_factor));
    window_mode           = sanitize_window_mode(static_cast<int>(window_mode));
    msaa_mode             = sanitize_msaa_mode(static_cast<int>(msaa_mode));
    if (msaa_mode == AntiAliasingMode::FXAA) {
        enable_fxaa = true;
    }
    anisotropic_filtering = sanitize_anisotropic_filtering(static_cast<int>(anisotropic_filtering));
    aspect_ratio          = sanitize_aspect_ratio(static_cast<int>(aspect_ratio));
    brightness            = sanitize_finite_float(brightness, 0.50f, 2.00f, 1.0f);
    audio_volume          = sanitize_finite_float(audio_volume, 0.0f, 2.0f, 1.0f);
    language              = sanitize_language(static_cast<int>(language));
    controller_index      = std::clamp(controller_index, 0, 3);
    control_scheme_preset = (control_scheme_preset < 0 || control_scheme_preset > 2) ? 0 : control_scheme_preset;
    left_stick_deadzone   = sanitize_finite_float(left_stick_deadzone, 0.0f, 0.9f, 0.15f);
    right_stick_deadzone  = sanitize_finite_float(right_stick_deadzone, 0.0f, 0.9f, 0.15f);
    trigger_threshold     = sanitize_finite_float(trigger_threshold, 0.05f, 0.95f, 0.35f);
    vibration_strength    = sanitize_finite_float(vibration_strength, 0.0f, 1.0f, 1.0f);
    log_max_file_mb       = std::clamp(log_max_file_mb, 1u, 256u);
    log_max_total_mb      = std::clamp(log_max_total_mb, log_max_file_mb, 2048u);
    log_max_files         = std::clamp(log_max_files, 1u, 128u);
}

std::string RuntimeConfig::resolve_config_path(const std::string& explicit_or_default_path) {
    return ngc::resolve_config_path(explicit_or_default_path, "config/vj_settings.json");
}

bool RuntimeConfig::save_to_json(const std::string& path) const {
    const std::string target = path.empty() ? resolve_config_path() : path;
    // Never overwrite tracked template file
    if (ngc::normalize_config_json_path(target).find("game_settings.template.json") != std::string::npos) {
        return false;
    }
    if (!ngc::ensure_config_parent_dir(target)) {
        return false;
    }
    RuntimeConfig clean = *this;
    clean.sanitize();

    std::ofstream out(target, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
        return false;
    }
    out << "{\n"
        << "  \"runtime_mode\": \"" << escape_json_str(clean.runtime_mode) << "\",\n"
        << "  \"iso_path\": \"" << escape_json_str(clean.iso_path) << "\",\n"
        << "  \"locale_overlay_path\": \"" << escape_json_str(clean.locale_overlay_path) << "\",\n"
        << "  \"save_dir\": \"" << escape_json_str(clean.save_dir) << "\",\n"
        << "  \"backend\": " << static_cast<int>(clean.backend) << ",\n"
        << "  \"render_width\": " << clean.render_width << ",\n"
        << "  \"render_height\": " << clean.render_height << ",\n"
        << "  \"internal_scale_factor\": " << clean.internal_scale_factor << ",\n"
        << "  \"window_mode\": " << static_cast<int>(clean.window_mode) << ",\n"
        << "  \"msaa_mode\": " << static_cast<int>(clean.msaa_mode) << ",\n"
        << "  \"enable_fxaa\": " << (clean.enable_fxaa ? "true" : "false") << ",\n"
        << "  \"anisotropic_filtering\": " << clean.anisotropic_filtering << ",\n"
        << "  \"aspect_ratio\": " << static_cast<int>(clean.aspect_ratio) << ",\n"
        << "  \"remove_cinesco_bars\": " << (clean.remove_cinesco_bars ? "true" : "false") << ",\n"
        << "  \"disable_copy_deflicker\": " << (clean.disable_copy_deflicker ? "true" : "false") << ",\n"
        << "  \"vsync\": " << (clean.vsync ? "true" : "false") << ",\n"
        << "  \"brightness\": " << clean.brightness << ",\n"
        << "  \"limit_fps_60\": " << (clean.limit_fps_60 ? "true" : "false") << ",\n"
        << "  \"audio_volume\": " << clean.audio_volume << ",\n"
        << "  \"audio_muted\": " << (clean.audio_muted ? "true" : "false") << ",\n"
        << "  \"language\": " << static_cast<int>(clean.language) << ",\n"
        << "  \"enable_hd_chinese_font\": " << (clean.enable_hd_chinese_font ? "true" : "false") << ",\n"
        << "  \"enable_xinput\": " << (clean.enable_xinput ? "true" : "false") << ",\n"
        << "  \"controller_index\": " << clean.controller_index << ",\n"
        << "  \"control_scheme_preset\": " << clean.control_scheme_preset << ",\n"
        << "  \"left_stick_deadzone\": " << clean.left_stick_deadzone << ",\n"
        << "  \"right_stick_deadzone\": " << clean.right_stick_deadzone << ",\n"
        << "  \"trigger_threshold\": " << clean.trigger_threshold << ",\n"
        << "  \"enable_vibration\": " << (clean.enable_vibration ? "true" : "false") << ",\n"
        << "  \"vibration_strength\": " << clean.vibration_strength << ",\n"
        << "  \"bind_gc_a\": " << clean.bind_gc_a << ",\n"
        << "  \"bind_gc_b\": " << clean.bind_gc_b << ",\n"
        << "  \"bind_gc_x\": " << clean.bind_gc_x << ",\n"
        << "  \"bind_gc_y\": " << clean.bind_gc_y << ",\n"
        << "  \"bind_gc_l\": " << clean.bind_gc_l << ",\n"
        << "  \"bind_gc_r\": " << clean.bind_gc_r << ",\n"
        << "  \"bind_gc_z\": " << clean.bind_gc_z << ",\n"
        << "  \"bind_gc_start\": " << clean.bind_gc_start << ",\n"
        << "  \"bind_guide_target\": " << clean.bind_guide_target << ",\n"
        << "  \"skip_launcher_gui\": " << (clean.skip_launcher_gui ? "true" : "false") << ",\n"
        << "  \"cheat_god_mode\": " << (clean.cheat_god_mode ? "true" : "false") << ",\n"
        << "  \"cheat_infinite_energy\": " << (clean.cheat_infinite_energy ? "true" : "false") << ",\n"
        << "  \"cheat_infinite_credits\": " << (clean.cheat_infinite_credits ? "true" : "false") << ",\n"
        << "  \"cheat_unlock_all\": " << (clean.cheat_unlock_all ? "true" : "false") << ",\n"
        << "  \"log_dir\": \"" << escape_json_str(clean.log_dir) << "\",\n"
        << "  \"log_level\": \"" << escape_json_str(clean.log_level) << "\",\n"
        << "  \"log_max_file_mb\": " << clean.log_max_file_mb << ",\n"
        << "  \"log_max_total_mb\": " << clean.log_max_total_mb << ",\n"
        << "  \"log_max_files\": " << clean.log_max_files << "\n"
        << "}\n";
    return static_cast<bool>(out);
}

RuntimeConfig RuntimeConfig::load_from_json(const std::string& path) {
    RuntimeConfig cfg{};
    const std::string target = path.empty() ? resolve_config_path() : path;
    std::ifstream in(target, std::ios::binary);
    if (!in.is_open()) {
        cfg.sanitize();
        return cfg;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    const std::string s = ss.str();

    cfg.runtime_mode           = extract_json_str(s, "runtime_mode", cfg.runtime_mode);
    cfg.iso_path               = extract_json_str(s, "iso_path", cfg.iso_path);
    cfg.locale_overlay_path    = extract_json_str(s, "locale_overlay_path", cfg.locale_overlay_path);
    cfg.save_dir               = extract_json_str(s, "save_dir", cfg.save_dir);
    cfg.backend                = sanitize_backend(extract_json_int(s, "backend", static_cast<int>(cfg.backend)));
    cfg.render_width           = static_cast<uint32_t>(std::clamp(
        extract_json_int(s, "render_width", static_cast<int>(cfg.render_width)),
        static_cast<int>(kMinRenderWidth), static_cast<int>(kMaxRenderWidth)));
    cfg.render_height          = static_cast<uint32_t>(std::clamp(
        extract_json_int(s, "render_height", static_cast<int>(cfg.render_height)),
        static_cast<int>(kMinRenderHeight), static_cast<int>(kMaxRenderHeight)));
    cfg.internal_scale_factor  = sanitize_internal_scale(extract_json_int(s, "internal_scale_factor", static_cast<int>(cfg.internal_scale_factor)));
    cfg.window_mode            = sanitize_window_mode(extract_json_int(s, "window_mode", static_cast<int>(cfg.window_mode)));
    cfg.msaa_mode              = sanitize_msaa_mode(extract_json_int(s, "msaa_mode", static_cast<int>(cfg.msaa_mode)));
    cfg.enable_fxaa            = extract_json_bool(s, "enable_fxaa", cfg.enable_fxaa);
    cfg.anisotropic_filtering  = sanitize_anisotropic_filtering(extract_json_int(s, "anisotropic_filtering", static_cast<int>(cfg.anisotropic_filtering)));
    cfg.aspect_ratio           = sanitize_aspect_ratio(extract_json_int(s, "aspect_ratio", static_cast<int>(cfg.aspect_ratio)));
    cfg.remove_cinesco_bars    = extract_json_bool(s, "remove_cinesco_bars", cfg.remove_cinesco_bars);
    cfg.disable_copy_deflicker = extract_json_bool(s, "disable_copy_deflicker", cfg.disable_copy_deflicker);
    cfg.vsync                  = extract_json_bool(s, "vsync", cfg.vsync);
    cfg.brightness             = extract_json_float(s, "brightness", cfg.brightness);
    cfg.limit_fps_60           = extract_json_bool(s, "limit_fps_60", cfg.limit_fps_60);
    cfg.audio_volume           = extract_json_float(s, "audio_volume", cfg.audio_volume);
    cfg.audio_muted            = extract_json_bool(s, "audio_muted", cfg.audio_muted);
    cfg.language               = sanitize_language(extract_json_int(s, "language", static_cast<int>(cfg.language)));
    cfg.enable_hd_chinese_font = extract_json_bool(s, "enable_hd_chinese_font", cfg.enable_hd_chinese_font);
    cfg.enable_xinput          = extract_json_bool(s, "enable_xinput", cfg.enable_xinput);
    cfg.controller_index       = extract_json_int(s, "controller_index", cfg.controller_index);
    cfg.control_scheme_preset  = extract_json_int(s, "control_scheme_preset", cfg.control_scheme_preset);
    cfg.left_stick_deadzone    = extract_json_float(s, "left_stick_deadzone", cfg.left_stick_deadzone);
    cfg.right_stick_deadzone   = extract_json_float(s, "right_stick_deadzone", cfg.right_stick_deadzone);
    cfg.trigger_threshold      = extract_json_float(s, "trigger_threshold", cfg.trigger_threshold);
    cfg.enable_vibration       = extract_json_bool(s, "enable_vibration", cfg.enable_vibration);
    cfg.vibration_strength     = extract_json_float(s, "vibration_strength", cfg.vibration_strength);
    cfg.bind_gc_a              = extract_json_int(s, "bind_gc_a", cfg.bind_gc_a);
    cfg.bind_gc_b              = extract_json_int(s, "bind_gc_b", cfg.bind_gc_b);
    cfg.bind_gc_x              = extract_json_int(s, "bind_gc_x", cfg.bind_gc_x);
    cfg.bind_gc_y              = extract_json_int(s, "bind_gc_y", cfg.bind_gc_y);
    cfg.bind_gc_l              = extract_json_int(s, "bind_gc_l", cfg.bind_gc_l);
    cfg.bind_gc_r              = extract_json_int(s, "bind_gc_r", cfg.bind_gc_r);
    cfg.bind_gc_z              = extract_json_int(s, "bind_gc_z", cfg.bind_gc_z);
    cfg.bind_gc_start          = extract_json_int(s, "bind_gc_start", cfg.bind_gc_start);
    cfg.bind_guide_target      = extract_json_int(s, "bind_guide_target", cfg.bind_guide_target);
    cfg.skip_launcher_gui      = extract_json_bool(s, "skip_launcher_gui", cfg.skip_launcher_gui);
    cfg.cheat_god_mode         = extract_json_bool(s, "cheat_god_mode", cfg.cheat_god_mode);
    cfg.cheat_infinite_energy  = extract_json_bool(s, "cheat_infinite_energy", cfg.cheat_infinite_energy);
    cfg.cheat_infinite_credits = extract_json_bool(s, "cheat_infinite_credits", cfg.cheat_infinite_credits);
    cfg.cheat_unlock_all       = extract_json_bool(s, "cheat_unlock_all", cfg.cheat_unlock_all);
    cfg.log_dir                = extract_json_str(s, "log_dir", cfg.log_dir);
    cfg.log_level              = extract_json_str(s, "log_level", cfg.log_level);
    cfg.log_max_file_mb        = static_cast<uint32_t>((std::max)(1, extract_json_int(s, "log_max_file_mb", static_cast<int>(cfg.log_max_file_mb))));
    cfg.log_max_total_mb       = static_cast<uint32_t>((std::max)(1, extract_json_int(s, "log_max_total_mb", static_cast<int>(cfg.log_max_total_mb))));
    cfg.log_max_files          = static_cast<uint32_t>((std::max)(1, extract_json_int(s, "log_max_files", static_cast<int>(cfg.log_max_files))));
    cfg.sanitize();
    return cfg;
}

void RuntimeConfig::apply_control_preset(int preset_idx) {
    control_scheme_preset = (preset_idx < 0 || preset_idx > 2) ? 0 : preset_idx;
    switch (control_scheme_preset) {
        case 1: // Bumper VFX (LB=Slow, RB=Mach Speed, LT=Zoom)
            bind_gc_a     = static_cast<int>(XboxInputSource::BtnA);
            bind_gc_b     = static_cast<int>(XboxInputSource::BtnB);
            bind_gc_x     = static_cast<int>(XboxInputSource::BtnX);
            bind_gc_y     = static_cast<int>(XboxInputSource::BtnY);
            bind_gc_l     = static_cast<int>(XboxInputSource::BtnLB);
            bind_gc_r     = static_cast<int>(XboxInputSource::BtnRB);
            bind_gc_z     = static_cast<int>(XboxInputSource::TriggerLT);
            bind_gc_start = static_cast<int>(XboxInputSource::BtnStart);
            break;
        case 2: // Classic Action (X=Punch, Y=Kick, A=Jump, B=Special)
            bind_gc_a     = static_cast<int>(XboxInputSource::BtnA);
            bind_gc_b     = static_cast<int>(XboxInputSource::BtnX);
            bind_gc_x     = static_cast<int>(XboxInputSource::BtnY);
            bind_gc_y     = static_cast<int>(XboxInputSource::BtnB);
            bind_gc_l     = static_cast<int>(XboxInputSource::TriggerLT);
            bind_gc_r     = static_cast<int>(XboxInputSource::TriggerRT);
            bind_gc_z     = static_cast<int>(XboxInputSource::BtnRB);
            bind_gc_start = static_cast<int>(XboxInputSource::BtnStart);
            break;
        case 0: // Standard GameCube -> Xbox (LT=Slow, RT=Mach Speed, RB=Zoom)
        default:
            bind_gc_a     = static_cast<int>(XboxInputSource::BtnA);
            bind_gc_b     = static_cast<int>(XboxInputSource::BtnB);
            bind_gc_x     = static_cast<int>(XboxInputSource::BtnX);
            bind_gc_y     = static_cast<int>(XboxInputSource::BtnY);
            bind_gc_l     = static_cast<int>(XboxInputSource::TriggerLT);
            bind_gc_r     = static_cast<int>(XboxInputSource::TriggerRT);
            bind_gc_z     = static_cast<int>(XboxInputSource::BtnRB);
            bind_gc_start = static_cast<int>(XboxInputSource::BtnStart);
            break;
    }
}

const char* RuntimeConfig::xbox_input_source_label(int src) {
    switch (static_cast<XboxInputSource>(src)) {
        case XboxInputSource::BtnA:      return "Xbox A";
        case XboxInputSource::BtnB:      return "Xbox B";
        case XboxInputSource::BtnX:      return "Xbox X";
        case XboxInputSource::BtnY:      return "Xbox Y";
        case XboxInputSource::BtnLB:     return "LB";
        case XboxInputSource::BtnRB:     return "RB";
        case XboxInputSource::TriggerLT: return "LT";
        case XboxInputSource::TriggerRT: return "RT";
        case XboxInputSource::BtnBack:   return "View (Back)";
        case XboxInputSource::BtnStart:  return "Menu (Start)";
        case XboxInputSource::BtnGuide:  return "Xbox [X] Guide";
        case XboxInputSource::BtnLStick: return "LS Click";
        case XboxInputSource::BtnRStick: return "RS Click";
        case XboxInputSource::DpadUp:    return "D-Pad Up";
        case XboxInputSource::DpadDown:  return "D-Pad Down";
        case XboxInputSource::DpadLeft:  return "D-Pad Left";
        case XboxInputSource::DpadRight: return "D-Pad Right";
        case XboxInputSource::None:
        default:                         return "Unbound";
    }
}

const char* RuntimeConfig::guide_action_label(int target) {
    switch (static_cast<GuideActionTarget>(target)) {
        case GuideActionTarget::GcStart: return "PAUSE / MENU (START)";
        case GuideActionTarget::GcZ:     return "VFX ZOOM IN (Z)";
        case GuideActionTarget::GcY:     return "PUNCH / ACTION (Y)";
        case GuideActionTarget::GcX:     return "KICK / ACTION (X)";
        case GuideActionTarget::GcL:     return "VFX SLOW (L)";
        case GuideActionTarget::GcR:     return "VFX MACH SPEED (R)";
        case GuideActionTarget::GcA:     return "JUMP / CONFIRM (A)";
        case GuideActionTarget::GcB:     return "DODGE / BACK (B)";
        case GuideActionTarget::Disabled:
        default:                         return "DISABLED";
    }
}

FramePacer::FramePacer(bool enabled, double target_hz)
    : target_hz_((target_hz > 1.0) ? target_hz : kNtscHz) {
    qpc_freq_    = query_qpc_freq_hz();
    frame_ticks_ = static_cast<uint64_t>(std::llround(static_cast<double>(qpc_freq_) / target_hz_));
    if (frame_ticks_ == 0u) frame_ticks_ = 1u;
    set_enabled(enabled);
}

FramePacer::~FramePacer() {
    set_enabled(false);
}

void FramePacer::set_enabled(bool enabled) {
    if (enabled_ == enabled) return;
    enabled_ = enabled;
#ifdef _WIN32
    if (enabled_ && !winmm_period_active_) {
        if (timeBeginPeriod(1) == TIMERR_NOERROR) {
            winmm_period_active_ = true;
        }
    } else if (!enabled_ && winmm_period_active_) {
        timeEndPeriod(1);
        winmm_period_active_ = false;
    }
#endif
    next_deadline_ticks_ = 0u;
}

void FramePacer::reset() {
    next_deadline_ticks_ = query_qpc_counter_now() + frame_ticks_;
}

uint64_t FramePacer::compute_next_step_us(
    uint64_t now_ticks,
    uint64_t& io_next_deadline_ticks,
    uint64_t qpc_freq,
    uint64_t frame_ticks
) noexcept {
    if (qpc_freq == 0u || frame_ticks == 0u) return 0u;
    if (io_next_deadline_ticks == 0u) {
        io_next_deadline_ticks = now_ticks + frame_ticks;
        return 0u;
    }
    if (now_ticks >= io_next_deadline_ticks) {
        const uint64_t behind = now_ticks - io_next_deadline_ticks;
        if (behind > frame_ticks * 3u) {
            io_next_deadline_ticks = now_ticks + frame_ticks;
        } else {
            io_next_deadline_ticks += frame_ticks;
        }
        return 0u;
    }
    const uint64_t wait_ticks = io_next_deadline_ticks - now_ticks;
    io_next_deadline_ticks += frame_ticks;
    return (wait_ticks * 1000000ull) / qpc_freq;
}

void FramePacer::wait_for_next_frame() {
    if (!enabled_) return;
    const uint64_t target_deadline = next_deadline_ticks_;
    const uint64_t now = query_qpc_counter_now();
    const uint64_t wait_us = compute_next_step_us(now, next_deadline_ticks_, qpc_freq_, frame_ticks_);
    if (wait_us == 0u || target_deadline == 0u) return;

#ifdef _WIN32
    uint64_t cur = now;
    while (cur < target_deadline) {
        const uint64_t rem_us = ((target_deadline - cur) * 1000000ull) / qpc_freq_;
        if (rem_us >= 2200ull) {
            const DWORD sleep_ms = static_cast<DWORD>((rem_us - 1200ull) / 1000ull);
            if (sleep_ms > 0u) {
                Sleep(sleep_ms);
            }
        } else {
            _mm_pause();
        }
        cur = query_qpc_counter_now();
    }
#else
    std::this_thread::sleep_for(std::chrono::microseconds(wait_us));
#endif
}

} // namespace vj
