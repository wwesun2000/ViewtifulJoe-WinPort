#include "vj_launcher_window.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <limits>
#include <sstream>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <windowsx.h>
#include <commdlg.h>
#include <shellapi.h>
#ifndef WM_DPICHANGED
#define WM_DPICHANGED 0x02E0
#endif
#endif

namespace vj::launcher {

namespace {

std::string region_from_game_id(const std::string& gid) {
    if (gid.size() < 4u) return "UNKNOWN";
    switch (gid[3]) {
        case 'J': return "NTSC-J";
        case 'E': return "NTSC-U";
        case 'P': return "PAL";
        default:  return "UNKNOWN";
    }
}

bool is_valid_gc_game_id(const std::array<uint8_t, 6>& bytes) noexcept {
    for (uint8_t b : bytes) {
        const bool alnum = (b >= '0' && b <= '9') || (b >= 'A' && b <= 'Z');
        if (!alnum) return false;
    }
    return true;
}

std::string to_lower_ascii(std::string s) {
    for (char& ch : s) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return s;
}

// UTF-8 safe display-column segmentation for pure-static discrete hint scrolling.
struct Utf8Glyph {
    size_t byte_offset;
    size_t byte_len;
    size_t display_cols;
};

size_t utf8_char_length(unsigned char lead) noexcept {
    if ((lead & 0x80u) == 0u) return 1u;
    if ((lead & 0xE0u) == 0xC0u) return 2u;
    if ((lead & 0xF0u) == 0xE0u) return 3u;
    if ((lead & 0xF8u) == 0xF0u) return 4u;
    return 1u;
}

std::vector<Utf8Glyph> decode_utf8_glyphs(const std::string& text) {
    std::vector<Utf8Glyph> glyphs;
    glyphs.reserve(text.size());
    size_t i = 0u;
    while (i < text.size()) {
        const unsigned char lead = static_cast<unsigned char>(text[i]);
        size_t len = utf8_char_length(lead);
        if (i + len > text.size()) {
            len = text.size() - i;
        }
        // Treat CJK / fullwidth 3-byte+ sequences as 2 display columns, ASCII/Latin as 1.
        const size_t cols = (len >= 3u) ? 2u : 1u;
        glyphs.push_back(Utf8Glyph{i, len, cols});
        i += len;
    }
    return glyphs;
}

std::vector<std::string> paginate_hint_text(const std::string& text, size_t window_cols) {
    std::vector<std::string> pages;
    if (text.empty()) {
        pages.emplace_back();
        return pages;
    }
    const size_t budget = std::max<size_t>(12u, window_cols);
    const std::vector<Utf8Glyph> glyphs = decode_utf8_glyphs(text);
    size_t idx = 0u;
    while (idx < glyphs.size()) {
        const size_t start_byte = glyphs[idx].byte_offset;
        size_t end_byte = start_byte;
        size_t used_cols = 0u;
        while (idx < glyphs.size()) {
            const auto& g = glyphs[idx];
            if (used_cols > 0u && used_cols + g.display_cols > budget) {
                break;
            }
            used_cols += g.display_cols;
            end_byte = g.byte_offset + g.byte_len;
            ++idx;
        }
        pages.push_back(text.substr(start_byte, end_byte - start_byte));
    }
    if (pages.empty()) {
        pages.emplace_back();
    }
    return pages;
}

} // namespace

LauncherModel::LauncherModel(std::string config_path)
    : config_path_(std::move(config_path)) {
    load_from_disk();
}

void LauncherModel::set_config_path(std::string path) {
    config_path_ = std::move(path);
}

const char* LauncherModel::pick_trilingual(const char* zh, const char* en, const char* ja) const noexcept {
    switch (config_.language) {
        case GameLanguage::English:           return en;
        case GameLanguage::Japanese:          return ja;
        case GameLanguage::SimplifiedChinese:
        default:                              return zh;
    }
}

void LauncherModel::load_from_disk() {
    const std::string resolved = RuntimeConfig::resolve_config_path(config_path_);
    config_ = RuntimeConfig::load_from_json(resolved);
    if (!config_.iso_path.empty()) {
        iso_summary_ = probe_iso_header(config_.iso_path);
    } else {
        iso_summary_ = IsoProbeSummary{};
    }
    reset_hint_scroll();
}

bool LauncherModel::save_to_disk() const {
    const std::string resolved = RuntimeConfig::resolve_config_path(config_path_);
    return config_.save_to_json(resolved);
}

void LauncherModel::reset_to_defaults() {
    const std::string preserved_iso = config_.iso_path;
    config_ = RuntimeConfig{};
    config_.iso_path = preserved_iso;
    if (!config_.iso_path.empty()) {
        iso_summary_ = probe_iso_header(config_.iso_path);
    } else {
        iso_summary_ = IsoProbeSummary{};
    }
    set_status_banner_message(pick_trilingual(
        "已恢复默认设置。",
        "Defaults restored.",
        "既定設定にリセットしました。"
    ));
}

void LauncherModel::set_config(const RuntimeConfig& cfg) {
    config_ = cfg;
    if (!config_.iso_path.empty()) {
        iso_summary_ = probe_iso_header(config_.iso_path);
    } else {
        iso_summary_ = IsoProbeSummary{};
    }
    reset_hint_scroll();
}

bool LauncherModel::is_supported_iso_extension(const std::string& path) noexcept {
    const size_t dot = path.find_last_of('.');
    if (dot == std::string::npos || dot + 1u >= path.size()) {
        return false;
    }
    const std::string ext = to_lower_ascii(path.substr(dot));
    return ext == ".iso" || ext == ".gcm";
}

IsoProbeSummary LauncherModel::probe_iso_header(const std::string& path) {
    IsoProbeSummary out{};
    if (path.empty()) {
        return out;
    }
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) {
        out.badge_text = "ISO NOT FOUND";
        return out;
    }
    std::array<uint8_t, 64> hdr{};
    in.read(reinterpret_cast<char*>(hdr.data()), static_cast<std::streamsize>(hdr.size()));
    const std::streamsize got = in.gcount();
    if (got < 32) {
        out.badge_text = "INVALID ISO HEADER";
        return out;
    }

    // Check GameCube DVD magic at offset 0x1C (0xC2339F3D)
    const uint32_t gc_magic =
        (static_cast<uint32_t>(hdr[0x1C]) << 24) |
        (static_cast<uint32_t>(hdr[0x1D]) << 16) |
        (static_cast<uint32_t>(hdr[0x1E]) << 8)  |
        static_cast<uint32_t>(hdr[0x1F]);

    std::array<uint8_t, 6> gid_bytes{};
    std::copy_n(hdr.begin(), 6u, gid_bytes.begin());
    if (!is_valid_gc_game_id(gid_bytes)) {
        out.badge_text = "UNRECOGNIZED IMAGE";
        return out;
    }

    out.game_id.assign(reinterpret_cast<const char*>(gid_bytes.data()), 6u);
    out.region_label = region_from_game_id(out.game_id);
    out.valid = (gc_magic == 0xC2339F3Du) || (out.game_id.rfind("GVF", 0u) == 0u);
    // Viewtiful Joe Revival (GVFJ08, NTSC-J) includes Sweet Mode; US/PAL GVF also verified if magic matches
    out.sweet_mode_detected = (out.game_id == "GVFJ08");

    if (out.valid) {
        out.badge_text = out.game_id + " · " + out.region_label + " · READY";
    } else {
        out.badge_text = out.game_id + " · CHECK HEADER";
    }
    return out;
}

bool LauncherModel::set_and_probe_iso(const std::string& path) {
    config_.iso_path = path;
    iso_summary_ = probe_iso_header(path);
    return iso_summary_.valid;
}

bool LauncherModel::handle_dropped_file(const std::string& path) {
    if (!is_supported_iso_extension(path)) {
        set_status_banner_message(pick_trilingual(
            "仅支持拖放 .iso / .gcm 合法游戏镜像。",
            "Only .iso / .gcm GameCube disc images are supported.",
            ".iso / .gcm 形式のディスクイメージのみ対応しています。"
        ));
        return false;
    }

    const bool ok = set_and_probe_iso(path);
    if (ok) {
        set_status_banner_message(std::string(pick_trilingual(
            "已拖放并探测镜像：",
            "Dropped & verified ISO: ",
            "イメージを検出しました："
        )) + iso_summary_.game_id + " (" + iso_summary_.region_label + ") — " + path);
    } else {
        set_status_banner_message(std::string(pick_trilingual(
            "拖放的镜像头校验未通过：",
            "Dropped image failed header check: ",
            "ヘッダ検証に失敗しました："
        )) + iso_summary_.badge_text);
    }
    return ok;
}

std::optional<ControlId> LauncherModel::hit_test(int32_t logical_x, int32_t logical_y) noexcept {
    for (const auto& ctrl : kLauncherControls) {
        if (ctrl.rect.contains(logical_x, logical_y)) {
            return ctrl.id;
        }
    }
    return std::nullopt;
}

bool LauncherModel::is_focusable(ControlId id) noexcept {
    return id != ControlId::IsoStatusBadge &&
           id != ControlId::SweetModeBadge &&
           id != ControlId::IsoPathBox &&
           id != ControlId::Count;
}

ControlId LauncherModel::first_focusable_control() noexcept {
    constexpr size_t kCount = static_cast<size_t>(ControlId::Count);
    for (size_t i = 0u; i < kCount; ++i) {
        const auto id = static_cast<ControlId>(i);
        if (is_focusable(id)) return id;
    }
    return ControlId::LaunchGame;
}

ControlId LauncherModel::last_focusable_control() noexcept {
    constexpr size_t kCount = static_cast<size_t>(ControlId::Count);
    for (size_t i = kCount; i > 0u; --i) {
        const auto id = static_cast<ControlId>(i - 1u);
        if (is_focusable(id)) return id;
    }
    return ControlId::LaunchGame;
}

void LauncherModel::set_focused_control(ControlId id) noexcept {
    if (is_focusable(id) && focused_ != id) {
        focused_ = id;
        reset_hint_scroll();
    }
}

ControlId LauncherModel::move_focus(int delta) noexcept {
    constexpr int kCount = static_cast<int>(ControlId::Count);
    if (delta == 0) return focused_;
    const int step = (delta > 0) ? 1 : -1;
    int idx = static_cast<int>(focused_);
    for (int iter = 0; iter < kCount; ++iter) {
        idx = (idx + step + kCount) % kCount;
        const auto candidate = static_cast<ControlId>(idx);
        if (is_focusable(candidate)) {
            if (focused_ != candidate) {
                focused_ = candidate;
                reset_hint_scroll();
            }
            return focused_;
        }
    }
    return focused_;
}

ControlId LauncherModel::navigate_focus(FocusNavDirection dir) noexcept {
    switch (dir) {
        case FocusNavDirection::Next:
            return move_focus(1);
        case FocusNavDirection::Prev:
            return move_focus(-1);
        case FocusNavDirection::First:
            set_focused_control(first_focusable_control());
            return focused_;
        case FocusNavDirection::Last:
            set_focused_control(last_focusable_control());
            return focused_;
        case FocusNavDirection::Up:
        case FocusNavDirection::Down:
        case FocusNavDirection::Left:
        case FocusNavDirection::Right: {
            const LayoutRect& cur = kLauncherControls[static_cast<size_t>(focused_)].rect;
            const int32_t cur_cx = cur.x + cur.w / 2;
            const int32_t cur_cy = cur.y + cur.h / 2;

            ControlId best = focused_;
            int64_t best_score = std::numeric_limits<int64_t>::max();
            bool found = false;

            for (const auto& ctrl : kLauncherControls) {
                if (ctrl.id == focused_ || !is_focusable(ctrl.id)) continue;
                const int32_t cx = ctrl.rect.x + ctrl.rect.w / 2;
                const int32_t cy = ctrl.rect.y + ctrl.rect.h / 2;
                const int32_t dx = cx - cur_cx;
                const int32_t dy = cy - cur_cy;

                int64_t primary = 0;
                int64_t secondary = 0;
                if (dir == FocusNavDirection::Up) {
                    if (dy >= -8) continue;
                    primary = -dy;
                    secondary = std::abs(dx);
                } else if (dir == FocusNavDirection::Down) {
                    if (dy <= 8) continue;
                    primary = dy;
                    secondary = std::abs(dx);
                } else if (dir == FocusNavDirection::Left) {
                    if (dx >= -8) continue;
                    primary = -dx;
                    secondary = std::abs(dy);
                } else {
                    if (dx <= 8) continue;
                    primary = dx;
                    secondary = std::abs(dy);
                }

                // Favor strong alignment along the requested axis for intuitive 2D panel navigation.
                const int64_t score = primary + secondary * 3;
                if (score < best_score) {
                    best_score = score;
                    best = ctrl.id;
                    found = true;
                }
            }

            if (found) {
                set_focused_control(best);
                return focused_;
            }
            // Wrap predictably when hitting an outer edge.
            return move_focus((dir == FocusNavDirection::Up || dir == FocusNavDirection::Left) ? -1 : 1);
        }
        default:
            return focused_;
    }
}

ControlState LauncherModel::control_state(ControlId id) const noexcept {
    if (pressed_.has_value() && *pressed_ == id) {
        return ControlState::Pressed;
    }
    if (focused_ == id) {
        return ControlState::Focused;
    }
    if (hovered_.has_value() && *hovered_ == id) {
        return ControlState::Hover;
    }
    return ControlState::Normal;
}

bool LauncherModel::is_english_ui(const RuntimeConfig& cfg) noexcept {
    return cfg.language == GameLanguage::English;
}

void LauncherModel::cycle_resolution() {
    size_t cur_idx = 1u;
    for (size_t i = 0u; i < kResolutionPresets.size(); ++i) {
        if (kResolutionPresets[i].width == config_.render_width &&
            kResolutionPresets[i].height == config_.render_height) {
            cur_idx = i;
            break;
        }
    }
    const size_t next_idx = (cur_idx + 1u) % kResolutionPresets.size();
    config_.render_width  = kResolutionPresets[next_idx].width;
    config_.render_height = kResolutionPresets[next_idx].height;
}

void LauncherModel::cycle_efb_scale() {
    const uint32_t clamped = std::clamp(config_.internal_scale_factor, 1u, 6u);
    config_.internal_scale_factor = (clamped >= 6u) ? 1u : (clamped + 1u);
}

void LauncherModel::cycle_aspect_ratio() {
    switch (config_.aspect_ratio) {
        case AspectRatioMode::Original_4_3:
            config_.aspect_ratio = AspectRatioMode::Widescreen_16_9;
            config_.remove_cinesco_bars = true;
            break;
        case AspectRatioMode::Widescreen_16_9:
            config_.aspect_ratio = AspectRatioMode::Ultrawide_21_9;
            config_.remove_cinesco_bars = true;
            break;
        case AspectRatioMode::Ultrawide_21_9:
        default:
            config_.aspect_ratio = AspectRatioMode::Original_4_3;
            config_.remove_cinesco_bars = false;
            break;
    }
}

void LauncherModel::cycle_window_mode() {
    switch (config_.window_mode) {
        case WindowMode::Windowed:
            config_.window_mode = WindowMode::BorderlessFullscreen;
            break;
        case WindowMode::BorderlessFullscreen:
            config_.window_mode = WindowMode::ExclusiveFullscreen;
            break;
        case WindowMode::ExclusiveFullscreen:
        default:
            config_.window_mode = WindowMode::Windowed;
            break;
    }
}

void LauncherModel::cycle_anti_aliasing() {
    switch (config_.msaa_mode) {
        case AntiAliasingMode::Off:
            config_.msaa_mode = AntiAliasingMode::MSAA_2x;
            config_.enable_fxaa = false;
            break;
        case AntiAliasingMode::MSAA_2x:
            config_.msaa_mode = AntiAliasingMode::MSAA_4x;
            config_.enable_fxaa = true;
            break;
        case AntiAliasingMode::MSAA_4x:
            config_.msaa_mode = AntiAliasingMode::MSAA_8x;
            config_.enable_fxaa = false;
            break;
        case AntiAliasingMode::MSAA_8x:
            config_.msaa_mode = AntiAliasingMode::FXAA;
            config_.enable_fxaa = true;
            break;
        case AntiAliasingMode::FXAA:
        default:
            config_.msaa_mode = AntiAliasingMode::Off;
            config_.enable_fxaa = false;
            break;
    }
}

void LauncherModel::cycle_language() {
    switch (config_.language) {
        case GameLanguage::SimplifiedChinese:
            config_.language = GameLanguage::Japanese;
            config_.locale_overlay_path = "assets/locales/ja_JP.json";
            break;
        case GameLanguage::Japanese:
            config_.language = GameLanguage::English;
            config_.locale_overlay_path = "assets/locales/en_US.json";
            break;
        case GameLanguage::English:
        default:
            config_.language = GameLanguage::SimplifiedChinese;
            config_.locale_overlay_path = "assets/locales/zh_CN.json";
            break;
    }
}

void LauncherModel::cycle_controller_preset() {
    const int next_preset = (config_.control_scheme_preset + 1) % 3;
    config_.apply_control_preset(next_preset);
}

void LauncherModel::set_volume_from_logical_x(int32_t logical_x) noexcept {
    const LayoutRect& r = kLauncherControls[static_cast<size_t>(ControlId::MasterVolume)].rect;
    if (r.w <= 0) return;
    const float t = std::clamp(
        static_cast<float>(logical_x - r.x) / static_cast<float>(r.w),
        0.0f,
        1.0f
    );
    config_.audio_volume = std::round(t * 20.0f) / 20.0f; // 5% increments
}

void LauncherModel::adjust_volume_step(int delta_steps) noexcept {
    if (delta_steps == 0) return;
    const float next = std::clamp(
        config_.audio_volume + static_cast<float>(delta_steps) * 0.05f,
        0.0f,
        1.0f
    );
    config_.audio_volume = std::round(next * 20.0f) / 20.0f;
}

LauncherCommand LauncherModel::handle_shortcut(LauncherShortcut shortcut) {
    switch (shortcut) {
        case LauncherShortcut::CtrlS:
            return activate_control(ControlId::SaveSettings);
        case LauncherShortcut::F5:
            if (config_.iso_path.empty()) {
                iso_summary_ = IsoProbeSummary{};
                set_status_banner_message(pick_trilingual(
                    "尚未选择镜像，请先浏览或拖放 .iso/.gcm。",
                    "No ISO selected. Browse or drag & drop an .iso/.gcm file.",
                    "ISO が未選択です。参照またはドラッグ＆ドロップしてください。"
                ));
            } else {
                const bool ok = set_and_probe_iso(config_.iso_path);
                if (ok) {
                    set_status_banner_message(std::string(pick_trilingual(
                        "已重新探测镜像：",
                        "Re-probed ISO: ",
                        "ISO を再検出しました："
                    )) + iso_summary_.game_id + " (" + iso_summary_.region_label + ")");
                } else {
                    set_status_banner_message(std::string(pick_trilingual(
                        "重新探测未通过：",
                        "ISO re-probe failed: ",
                        "ISO の再検出に失敗しました："
                    )) + iso_summary_.badge_text);
                }
            }
            return LauncherCommand::ReprobeIso;
        case LauncherShortcut::Escape:
            launch_requested_ = false;
            set_status_banner_message(pick_trilingual(
                "已取消启动并退出启动器。",
                "Launch canceled.",
                "起動をキャンセルしました。"
            ));
            return LauncherCommand::CancelExit;
        case LauncherShortcut::None:
        default:
            return LauncherCommand::None;
    }
}

namespace {
struct CheatControl {
    ControlId id;
    bool RuntimeConfig::*setting;
    const char* zh;
    const char* en;
    const char* ja;
    const char* description;
};

constexpr CheatControl kCheats[] = {
    {ControlId::GodMode, &RuntimeConfig::cheat_god_mode, "无敌模式（满血锁定）", "God Mode", "無敵モード", "Full hearts"},
    {ControlId::InfiniteVfx, &RuntimeConfig::cheat_infinite_energy, "无限 VFX 能量", "Infinite VFX", "VFX 無制限", "Full VFX gauge"},
    {ControlId::InfiniteCredits, &RuntimeConfig::cheat_infinite_credits, "无限 V 点 & 残机", "Infinite Credits", "Vポイント・残機無制限", "V-Points and lives"},
    {ControlId::UnlockAll, &RuntimeConfig::cheat_unlock_all, "全解锁 / 甜蜜模式", "Unlock All", "全解放 / スウィート", "Hidden modes and characters"}
};

const CheatControl* cheat_control(ControlId id) noexcept {
    for (const auto& cheat : kCheats)
        if (cheat.id == id) return &cheat;
    return nullptr;
}
} // namespace

bool LauncherModel::control_checked(ControlId id) const noexcept {
    if (const auto* cheat = cheat_control(id)) return config_.*cheat->setting;
    switch (id) {
        case ControlId::BackendVulkan: return config_.backend == GraphicsBackend::Vulkan13;
        case ControlId::BackendD3D11: return config_.backend == GraphicsBackend::Direct3D11;
        case ControlId::FrameLock60: return config_.limit_fps_60;
        case ControlId::VSync: return config_.vsync;
        case ControlId::ComicFontOverlay: return config_.enable_hd_chinese_font;
        case ControlId::AudioMute: return config_.audio_muted;
        case ControlId::EnableXInput: return config_.enable_xinput;
        case ControlId::Vibration: return config_.enable_vibration;
        default: return false;
    }
}

LauncherCommand LauncherModel::activate_control(ControlId id) {
    if (is_focusable(id)) {
        focused_ = id;
    }
    if (const auto* cheat = cheat_control(id)) {
        config_.*cheat->setting = !(config_.*cheat->setting);
        return LauncherCommand::None;
    }
    switch (id) {
        case ControlId::BackendVulkan:
            config_.backend = GraphicsBackend::Vulkan13;
            return LauncherCommand::None;
        case ControlId::BackendD3D11:
            config_.backend = GraphicsBackend::Direct3D11;
            return LauncherCommand::None;
        case ControlId::Resolution:
            cycle_resolution();
            return LauncherCommand::None;
        case ControlId::EfbScale:
            cycle_efb_scale();
            return LauncherCommand::None;
        case ControlId::AspectRatio:
            cycle_aspect_ratio();
            return LauncherCommand::None;
        case ControlId::WindowMode:
            cycle_window_mode();
            return LauncherCommand::None;
        case ControlId::AntiAliasing:
            cycle_anti_aliasing();
            return LauncherCommand::None;
        case ControlId::FrameLock60:
            config_.limit_fps_60 = !config_.limit_fps_60;
            return LauncherCommand::None;
        case ControlId::VSync:
            config_.vsync = !config_.vsync;
            return LauncherCommand::None;
        case ControlId::BrowseIso:
            return LauncherCommand::BrowseIso;
        case ControlId::Language:
            cycle_language();
            set_status_banner_message(pick_trilingual(
                "界面语言已切换为简体中文。",
                "UI language switched to English.",
                "表示言語を日本語に切り替えました。"
            ));
            return LauncherCommand::None;
        case ControlId::ComicFontOverlay:
            config_.enable_hd_chinese_font = !config_.enable_hd_chinese_font;
            return LauncherCommand::None;
        case ControlId::MasterVolume: {
            const float next = (config_.audio_volume >= 0.99f) ? 0.0f : (config_.audio_volume + 0.10f);
            config_.audio_volume = std::clamp(std::round(next * 10.0f) / 10.0f, 0.0f, 1.0f);
            return LauncherCommand::None;
        }
        case ControlId::AudioMute:
            config_.audio_muted = !config_.audio_muted;
            return LauncherCommand::None;
        case ControlId::EnableXInput:
            config_.enable_xinput = !config_.enable_xinput;
            return LauncherCommand::None;
        case ControlId::Vibration:
            config_.enable_vibration = !config_.enable_vibration;
            return LauncherCommand::None;
        case ControlId::ControllerPreset:
            cycle_controller_preset();
            return LauncherCommand::None;
        case ControlId::SaveSettings:
            if (save_to_disk()) {
                set_status_banner_message(pick_trilingual(
                    "设置已保存（Ctrl+S）。",
                    "Settings saved (Ctrl+S).",
                    "設定を保存しました (Ctrl+S)。"
                ));
            } else {
                set_status_banner_message(pick_trilingual(
                    "保存失败。",
                    "Save failed.",
                    "保存に失敗しました。"
                ));
            }
            return LauncherCommand::SaveSettings;
        case ControlId::ResetDefaults:
            reset_to_defaults();
            return LauncherCommand::ResetDefaults;
        case ControlId::LaunchGame:
            (void)save_to_disk();
            launch_requested_ = true;
            return LauncherCommand::LaunchGame;
        case ControlId::IsoPathBox:
        case ControlId::IsoStatusBadge:
        case ControlId::SweetModeBadge:
        case ControlId::Count:
        default:
            return LauncherCommand::None;
    }
}

std::string LauncherModel::format_window_title() const {
    return pick_trilingual(
        "红侠乔伊：复活 (GVFJ08) — 零动效漫画静态启动器",
        "Viewtiful Joe Revival (GVFJ08) — Static Comic Launcher",
        "ビューティフル ジョー リバイバル (GVFJ08) — 静的ランチャー"
    );
}

std::string LauncherModel::format_section_header(bool right_panel) const {
    if (!right_panel) {
        return pick_trilingual(
            "显示与图形设置",
            "DISPLAY & GRAPHICS",
            "表示・グラフィック設定"
        );
    }
    return pick_trilingual(
        "镜像、语言与输入",
        "ISO, LANGUAGE & INPUT",
        "ISO・言語・入力設定"
    );
}

std::string LauncherModel::format_default_subtitle() const {
    return pick_trilingual(
        "GVFJ08 · 零动效漫画静态启动器 (Tab/方向键导航 · 滚轮翻阅长提示 · Ctrl+S 保存 · F5 重探 · Esc 退出)",
        "GVFJ08 · Zero-Motion Static Launcher (Tab/Arrows Nav · Wheel Scroll · Ctrl+S Save · F5 Re-probe · Esc Exit)",
        "GVFJ08 · ゼロモーション静的ランチャー (Tab/矢印移動 · ホイール閲覧 · Ctrl+S 保存 · F5 再検出 · Esc 終了)"
    );
}

std::string LauncherModel::format_control_hint(ControlId id) const {
    if (const auto* cheat = cheat_control(id))
        return pick_trilingual(cheat->zh, cheat->en, cheat->ja);
    switch (id) {
        case ControlId::BackendVulkan:
            return pick_trilingual(
                "选择 Vulkan 1.3 现代图形后端，适合高帧率与低驱动开销。",
                "Select Vulkan 1.3 backend for low-overhead modern rendering.",
                "低オーバーヘッドな Vulkan 1.3 描画バックエンドを選択します。"
            );
        case ControlId::BackendD3D11:
            return pick_trilingual(
                "选择 Direct3D 11 稳定图形后端，兼容性最佳。",
                "Select Direct3D 11 backend for broad Windows driver compatibility.",
                "高い互換性を持つ Direct3D 11 描画バックエンドを選択します。"
            );
        case ControlId::Resolution:
            return pick_trilingual(
                "按回车或空格切换窗口/全屏输出分辨率（720p ~ 4K）。",
                "Press Enter or Space to cycle display resolution (720p to 4K).",
                "Enter または Space で出力解像度 (720p～4K) を切り替えます。"
            );
        case ControlId::EfbScale:
            return pick_trilingual(
                "调整 GameCube 内部渲染倍率（1x 原生 480p 至 6x 超采样）。",
                "Cycle GameCube internal EFB scale from 1x native 480p up to 6x.",
                "内部 EFB 解像度倍率を 1x (480p) から 6x まで切り替えます。"
            );
        case ControlId::AspectRatio:
            return pick_trilingual(
                "切换 4:3 原比例、16:9 真宽屏与 21:9 超宽屏（自动保持 2D HUD 居中）。",
                "Switch between 4:3, true 16:9 widescreen, and 21:9 ultrawide with centered 2D HUD.",
                "4:3、真の 16:9 ワイド、21:9 ウルトラワイドを切り替えます。"
            );
        case ControlId::WindowMode:
            return pick_trilingual(
                "切换窗口化、无边框全屏或独占全屏模式。",
                "Cycle Windowed, Borderless Fullscreen, and Exclusive Fullscreen modes.",
                "ウィンドウ、ボーダレス全画面、排他フルスクリーンを切り替えます。"
            );
        case ControlId::AntiAliasing:
            return pick_trilingual(
                "切换 MSAA 2x/4x/8x 或 FXAA 抗锯齿，保持卡通描边清晰。",
                "Cycle MSAA 2x/4x/8x and FXAA while keeping cel outlines crisp.",
                "セル輪郭を保ちながら MSAA 2x/4x/8x・FXAA を切り替えます。"
            );
        case ControlId::FrameLock60:
            return pick_trilingual(
                "锁定 59.94Hz NTSC 原生帧率，避免物理或音频加速。",
                "Lock frame pacing to native 59.94Hz NTSC timing.",
                "NTSC 準拠の 59.94Hz フレーム制限を切り替えます。"
            );
        case ControlId::VSync:
            return pick_trilingual(
                "开启或关闭垂直同步，消除画面撕裂。",
                "Toggle vertical sync to eliminate screen tearing.",
                "画面のティアリングを防ぐ垂直同期 (VSync) を切り替えます。"
            );
        case ControlId::BrowseIso:
            return pick_trilingual(
                "选择本地合法 .iso / .gcm 镜像，或直接拖放到窗口（F5 可重新探测）。",
                "Browse for a legal .iso / .gcm disc image, or drag & drop it here (F5 re-probes).",
                "合法な .iso / .gcm イメージを選択するか、ウィンドウへドロップします (F5 再検出)。"
            );
        case ControlId::Language:
            return pick_trilingual(
                "即时切换简体中文、日语与英语界面及游戏原地汉化。",
                "Instantly switch UI and in-place game localization between zh-CN, ja-JP, and en-US.",
                "日本語・簡体字中国語・英語の表示言語を即座に切り替えます。"
            );
        case ControlId::ComicFontOverlay:
            return pick_trilingual(
                "启用游戏内高清中文原地汉化替换，贴近漫画字体并保持原版配色。",
                "Enable in-place HD Chinese localization preserving original comic styling and colors.",
                "ゲーム内の高精細ローカライズ置換（原版配色維持）を切り替えます。"
            );
        case ControlId::MasterVolume:
            return pick_trilingual(
                "使用左右方向键、+/- 或鼠标滚轮按 5% 精确调节主音量。",
                "Adjust master volume in 5% steps using Left/Right, +/-, or the mouse wheel.",
                "左右キー、+/-、またはマウスホイールで音量を 5% 単位で調整します。"
            );
        case ControlId::AudioMute:
            return pick_trilingual(
                "一键静音或恢复音频输出。",
                "Mute or unmute all game audio output.",
                "ゲーム音声のミュートを切り替えます。"
            );
        case ControlId::EnableXInput:
            return pick_trilingual(
                "启用 Xbox/XInput 手柄低延迟输入映射。",
                "Enable low-latency XInput controller mapping.",
                "XInput コントローラー入力マッピングを有効化します。"
            );
        case ControlId::Vibration:
            return pick_trilingual(
                "开启或关闭手柄双马达震动反馈。",
                "Toggle controller rumble vibration feedback.",
                "コントローラーのバイブレーションを切り替えます。"
            );
        case ControlId::ControllerPreset:
            return pick_trilingual(
                "在标准 GC 手柄、肩键 VFX 与经典动作预设间切换。",
                "Cycle Standard GC, Bumper VFX, and Classic Action controller layouts.",
                "標準 GC・バンパー VFX・クラシック操作プリセットを切り替えます。"
            );
        case ControlId::SaveSettings:
            return pick_trilingual(
                "将当前图形、语言与手柄配置保存到磁盘（快捷键 Ctrl+S）。",
                "Save current graphics, language, and controller settings to disk (Ctrl+S).",
                "現在の設定をディスクへ保存します (ショートカット Ctrl+S)。"
            );
        case ControlId::ResetDefaults:
            return pick_trilingual(
                "恢复推荐默认设置（保留当前已选择的 ISO 镜像路径）。",
                "Restore recommended default settings while keeping the selected ISO path.",
                "選択中の ISO パスを保持したまま既定設定へ戻します。"
            );
        case ControlId::LaunchGame:
            return pick_trilingual(
                "保存设置并立即启动 Viewtiful Joe: Revival（按 Esc 取消退出）。",
                "Save settings and launch Viewtiful Joe: Revival (press Esc to cancel).",
                "設定を保存してゲームを起動します (Esc でキャンセル)。"
            );
        default:
            return format_default_subtitle();
    }
}

void LauncherModel::set_status_banner_message(std::string msg) {
    status_msg_ = std::move(msg);
    reset_hint_scroll();
}

std::string LauncherModel::active_hint_or_status_text() const {
    if (!status_msg_.empty()) {
        return status_msg_;
    }
    return format_control_hint(focused_) + "  |  " + format_default_subtitle();
}

void LauncherModel::reset_hint_scroll() noexcept {
    hint_scroll_offset_ = 0u;
    wheel_remainder_ = 0;
}

size_t LauncherModel::max_hint_scroll_offset(size_t window_cols) const noexcept {
    const std::vector<std::string> pages = paginate_hint_text(active_hint_or_status_text(), window_cols);
    return (pages.size() > 1u) ? (pages.size() - 1u) : 0u;
}

bool LauncherModel::scroll_hint_steps(int step_delta, size_t window_cols) noexcept {
    const size_t max_off = max_hint_scroll_offset(window_cols);
    if (hint_scroll_offset_ > max_off) {
        hint_scroll_offset_ = max_off;
    }
    if (step_delta == 0 || max_off == 0u) {
        return false;
    }
    const size_t prev = hint_scroll_offset_;
    if (step_delta > 0) {
        const size_t inc = static_cast<size_t>(step_delta);
        hint_scroll_offset_ = (hint_scroll_offset_ + inc > max_off) ? max_off : (hint_scroll_offset_ + inc);
    } else {
        const size_t dec = static_cast<size_t>(-step_delta);
        hint_scroll_offset_ = (dec >= hint_scroll_offset_) ? 0u : (hint_scroll_offset_ - dec);
    }
    return hint_scroll_offset_ != prev;
}

bool LauncherModel::scroll_hint_by_wheel(int wheel_delta, size_t window_cols) noexcept {
    if (wheel_delta == 0) return false;
    // Standard Win32 convention: negative wheel_delta scrolls downward/forward to next page;
    // positive wheel_delta scrolls upward/backward to previous page.
    wheel_remainder_ += wheel_delta;
    int steps = 0;
    while (wheel_remainder_ >= kWheelNotchDelta) {
        wheel_remainder_ -= kWheelNotchDelta;
        --steps;
    }
    while (wheel_remainder_ <= -kWheelNotchDelta) {
        wheel_remainder_ += kWheelNotchDelta;
        ++steps;
    }
    if (steps == 0) return false;
    return scroll_hint_steps(steps, window_cols);
}

std::string LauncherModel::visible_hint_window_text(size_t window_cols) const {
    const std::vector<std::string> pages = paginate_hint_text(active_hint_or_status_text(), window_cols);
    const size_t clamped = std::min(hint_scroll_offset_, pages.size() - 1u);
    if (pages.size() <= 1u) {
        return pages[clamped];
    }
    std::ostringstream oss;
    oss << "[" << (clamped + 1u) << "/" << pages.size() << "] " << pages[clamped];
    return oss.str();
}

std::string LauncherModel::format_control_label(ControlId id) const {
    if (const auto* cheat = cheat_control(id))
        return pick_trilingual(cheat->zh, cheat->en, cheat->ja);
    switch (id) {
        case ControlId::BackendVulkan:    return "Vulkan 1.3";
        case ControlId::BackendD3D11:     return "Direct3D 11";
        case ControlId::Resolution:       return pick_trilingual("输出分辨率", "Resolution", "出力解像度");
        case ControlId::EfbScale:         return pick_trilingual("内部分辨率", "Internal Scale", "内部倍率");
        case ControlId::AspectRatio:      return pick_trilingual("画面比例", "Aspect Ratio", "アスペクト比");
        case ControlId::WindowMode:       return pick_trilingual("窗口模式", "Window Mode", "ウィンドウ");
        case ControlId::AntiAliasing:     return pick_trilingual("抗锯齿", "Anti-Aliasing", "アンチエイリアス");
        case ControlId::FrameLock60:      return pick_trilingual("锁定 60 FPS", "60Hz Lock", "60 FPS 固定");
        case ControlId::VSync:            return pick_trilingual("垂直同步", "VSync", "垂直同期 (VSync)");
        case ControlId::BrowseIso:        return pick_trilingual("浏览 ISO...", "Browse...", "ISO を参照...");
        case ControlId::Language:         return pick_trilingual("界面语言", "Language", "表示言語");
        case ControlId::ComicFontOverlay: return pick_trilingual("原地高清汉化", "In-Place HD Chinese", "高精細ローカライズ");
        case ControlId::MasterVolume:     return pick_trilingual("主音量", "Volume", "マスター音量");
        case ControlId::AudioMute:        return pick_trilingual("静音", "Mute", "ミュート");
        case ControlId::EnableXInput:     return pick_trilingual("启用 XInput", "XInput", "XInput 有効");
        case ControlId::Vibration:        return pick_trilingual("手柄震动", "Rumble", "バイブレーション");
        case ControlId::ControllerPreset: return pick_trilingual("按键预设", "Preset", "操作プリセット");
        case ControlId::SaveSettings:     return pick_trilingual("保存设置", "SAVE SETTINGS", "設定を保存");
        case ControlId::ResetDefaults:    return pick_trilingual("恢复默认", "RESET DEFAULTS", "既定に戻す");
        case ControlId::LaunchGame:       return pick_trilingual("启动游戏", "LAUNCH GAME", "ゲーム起動");
        default:                          return "";
    }
}

std::string LauncherModel::format_control_value(ControlId id) const {
    switch (id) {
        case ControlId::Resolution: {
            std::ostringstream oss;
            oss << config_.render_width << "x" << config_.render_height;
            return oss.str();
        }
        case ControlId::EfbScale: {
            const uint32_t s = std::clamp(config_.internal_scale_factor, 1u, 6u);
            if (s == 1u) {
                return pick_trilingual("1x (原生 480p)", "1x (Native 480p)", "1x (ネイティブ 480p)");
            }
            return std::to_string(s) + "x";
        }
        case ControlId::AspectRatio:
            switch (config_.aspect_ratio) {
                case AspectRatioMode::Original_4_3:
                    return pick_trilingual("4:3 原比例", "4:3 Original", "4:3 オリジナル");
                case AspectRatioMode::Ultrawide_21_9:
                    return pick_trilingual("21:9 超宽", "21:9 Ultrawide", "21:9 ウルトラワイド");
                case AspectRatioMode::Widescreen_16_9:
                default:
                    return pick_trilingual("16:9 真宽屏", "16:9 Widescreen", "16:9 ワイド");
            }
        case ControlId::WindowMode:
            switch (config_.window_mode) {
                case WindowMode::Windowed:
                    return pick_trilingual("窗口化", "Windowed", "ウィンドウ表示");
                case WindowMode::ExclusiveFullscreen:
                    return pick_trilingual("独占全屏", "Exclusive Fullscreen", "排他フルスクリーン");
                case WindowMode::BorderlessFullscreen:
                default:
                    return pick_trilingual("无边框全屏", "Borderless Fullscreen", "ボーダレス全画面");
            }
        case ControlId::AntiAliasing:
            switch (config_.msaa_mode) {
                case AntiAliasingMode::Off:     return config_.enable_fxaa ? "FXAA" : pick_trilingual("关闭", "Off", "オフ");
                case AntiAliasingMode::MSAA_2x: return "MSAA 2x";
                case AntiAliasingMode::MSAA_4x: return config_.enable_fxaa ? "MSAA 4x + FXAA" : "MSAA 4x";
                case AntiAliasingMode::MSAA_8x: return "MSAA 8x";
                case AntiAliasingMode::FXAA:    return "FXAA";
                default:                        return "MSAA 4x";
            }
        case ControlId::Language:
            switch (config_.language) {
                case GameLanguage::Japanese:          return "日本語 (Original)";
                case GameLanguage::English:           return "English";
                case GameLanguage::SimplifiedChinese:
                default:                              return "简体中文 (漫画高清)";
            }
        case ControlId::ControllerPreset:
            switch (config_.control_scheme_preset) {
                case 1:  return pick_trilingual("肩键 VFX 预设", "Bumper VFX", "バンパー VFX");
                case 2:  return pick_trilingual("经典动作预设", "Classic Action", "クラシック操作");
                case 0:
                default: return pick_trilingual("标准 GC 手柄", "Standard GC", "標準 GC 配列");
            }
        case ControlId::MasterVolume: {
            const int pct = static_cast<int>(std::round(std::clamp(config_.audio_volume, 0.0f, 1.0f) * 100.0f));
            return std::to_string(pct) + "%";
        }
        case ControlId::IsoPathBox:
            if (config_.iso_path.empty()) {
                return pick_trilingual("(未选择镜像 — 可拖放 .iso/.gcm)", "(No ISO — Drag & Drop .iso/.gcm)", "(ISO 未選択 — .iso/.gcm をドロップ)");
            }
            return config_.iso_path;
        case ControlId::IsoStatusBadge:
            if (iso_summary_.badge_text == "NO ISO SELECTED") {
                return pick_trilingual("未选择镜像", "NO ISO SELECTED", "ISO 未選択");
            }
            if (iso_summary_.badge_text == "ISO NOT FOUND") {
                return pick_trilingual("未找到镜像文件", "ISO NOT FOUND", "ISO が見つかりません");
            }
            if (iso_summary_.badge_text == "INVALID ISO HEADER") {
                return pick_trilingual("镜像头无效", "INVALID ISO HEADER", "無効な ISO ヘッダ");
            }
            if (iso_summary_.badge_text == "UNRECOGNIZED IMAGE") {
                return pick_trilingual("无法识别的镜像", "UNRECOGNIZED IMAGE", "未対応のイメージ");
            }
            return iso_summary_.badge_text;
        case ControlId::SweetModeBadge:
            if (iso_summary_.sweet_mode_detected) {
                return pick_trilingual(
                    "甜蜜模式：已检测到 (GVFJ08)",
                    "SWEET MODE: DETECTED (GVFJ08)",
                    "スイートモード：検出済み (GVFJ08)"
                );
            }
            return pick_trilingual(
                "甜蜜模式：待机",
                "SWEET MODE: STANDBY",
                "スイートモード：待機"
            );
        default:
            return "";
    }
}

#ifdef _WIN32

namespace {

using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
using AdjustWindowRectExForDpiFn = BOOL(WINAPI*)(LPRECT, DWORD, BOOL, DWORD, UINT);
using SetProcessDpiAwarenessContextFn = BOOL(WINAPI*)(void*);

void enable_per_monitor_dpi_awareness() noexcept {
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (!user32) return;
    auto fn = reinterpret_cast<SetProcessDpiAwarenessContextFn>(
        GetProcAddress(user32, "SetProcessDpiAwarenessContext"));
    if (fn) {
        // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 == ((DPI_AWARENESS_CONTEXT)-4)
        (void)fn(reinterpret_cast<void*>(static_cast<intptr_t>(-4)));
    }
}

uint32_t query_window_dpi(HWND hwnd) noexcept {
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32 && hwnd) {
        auto get_dpi_fn = reinterpret_cast<GetDpiForWindowFn>(
            GetProcAddress(user32, "GetDpiForWindow"));
        if (get_dpi_fn) {
            const UINT raw = get_dpi_fn(hwnd);
            if (raw > 0u) {
                return DpiMetrics::clamp_dpi(static_cast<uint32_t>(raw));
            }
        }
    }
    HDC hdc = GetDC(hwnd);
    uint32_t fallback_dpi = kBaseDpi;
    if (hdc) {
        const int px = GetDeviceCaps(hdc, LOGPIXELSX);
        if (px > 0) {
            fallback_dpi = DpiMetrics::clamp_dpi(static_cast<uint32_t>(px));
        }
        ReleaseDC(hwnd, hdc);
    }
    return fallback_dpi;
}

void adjust_window_rect_for_dpi(RECT& rc, DWORD style, DWORD ex_style, uint32_t dpi) noexcept {
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32) {
        auto adj_fn = reinterpret_cast<AdjustWindowRectExForDpiFn>(
            GetProcAddress(user32, "AdjustWindowRectExForDpi"));
        if (adj_fn && adj_fn(&rc, style, FALSE, ex_style, static_cast<UINT>(dpi))) {
            return;
        }
    }
    AdjustWindowRectEx(&rc, style, FALSE, ex_style);
}

std::wstring utf8_to_wide(const std::string& utf8) {
    if (utf8.empty()) return {};
    const int needed = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), static_cast<int>(utf8.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), static_cast<int>(utf8.size()), out.data(), needed);
    return out;
}

std::string wide_to_utf8(const std::wstring& wide) {
    if (wide.empty()) return {};
    const int needed = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return {};
    std::string out(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()), out.data(), needed, nullptr, nullptr);
    return out;
}

// The same logical drawing coordinates drive the window, the BMP and hit testing.
class ComicCanvas {
public:
    explicit ComicCanvas(HDC dc, const LauncherModel& model) : dc_(dc), model_(model) {}

    void draw() {
        gradient({0, 0, 1040, 680}, 0x111524, 0x171C30);
        polygon({{0,120},{340,120},{220,680},{0,680}}, 0x191E30);
        polygon({{460,120},{560,120},{440,680},{340,680}}, 0x1B2033);
        polygon({{740,120},{920,120},{800,680},{620,680}}, 0x1D2235);
        dots(118, 662, 10, 0x242A3E);
        gradient({0,18,680,96}, 0xD91628, 0xEE2436);
        gradient({680,18,360,96}, 0xEE2436, 0xB00E1E);
        dots(20, 112, 8, 0xC21B30);
        polygon({{620,18},{670,18},{615,111},{565,111}}, 0xF75737);
        polygon({{682,18},{704,18},{649,111},{627,111}}, 0xEF5864);
        rect({0,111,1040,4}, ink);
        for (int y : {0, 662}) {
            rect({0,y,1040,18}, 0x07080D);
            for (int x = 6; x < 1040; x += 32) box({x,y+4,18,10}, 0xE8EBEF, 0xE8EBEF, 0, 5);
        }

        polygon({{30,36},{94,36},{82,98},{42,98}}, ink);
        polygon({{26,32},{90,32},{78,94},{38,94}}, gold, 3);
        polygon({{40,44},{55,82},{66,82},{80,44},{68,44},{60,68},{52,44}}, 0xD91628, 2);
        label({110,28,500,42}, "VIEWTIFUL JOE: REVIVAL", 38, ink, DT_LEFT, FW_BLACK, L"Impact");
        label({107,25,500,42}, "VIEWTIFUL JOE: REVIVAL", 38, white, DT_LEFT, FW_BLACK, L"Impact");
        badge({108,74,146,24}, "PC NATIVE AOT x64", gold);
        badge({262,74,106,24}, "VULKAN 1.3", cyan);
        badge({376,74,136,24}, tr("高清中文原地汉化", "IN-PLACE HD TEXT", "高精細ローカライズ"), 0x4ADE80);
        box({704,34,316,70}, ink, ink, 0, 16);
        box({700,30,316,70}, 0x141827, ink, 3, 16);
        box({700,30,10,70}, gold, gold, 0, 8);
        const auto& iso = model_.iso_summary();
        label({724,34,282,23}, tr("当前镜像状态 · DISC STATUS","DISC STATUS","ディスク状態 · DISC STATUS"), 12, muted, DT_LEFT);
        std::string status = model_.format_control_value(ControlId::IsoStatusBadge);
        if (iso.valid) {
            status = iso.game_id + " · " + iso.region_label;
            if (iso.sweet_mode_detected) status += std::string(" · ") + tr("甜蜜模式就绪","Sweet Mode ready","スウィート対応");
        }
        label({724,56,282,24}, status, 16, white, DT_LEFT, FW_BOLD, L"Microsoft YaHei UI", true);
        label({724,79,282,16}, tr("支持直接拖放 .iso / .gcm","Drop an .iso or .gcm here","ISO / GCM をドロップ"), 11, iso.valid ? 0x4ADE80 : muted, DT_LEFT);

        card(24,132,444,model_.format_section_header(false),"DISPLAY & GRAPHICS",0xE11D2E);
        card(532,132,256,model_.format_section_header(true),"DISC, LOCALE & INPUT",cyan);
        card(532,404,172,tr("英雄作弊功能（实时生效）","Live gameplay cheats","ヒーローチート（即時反映）"),"VFX CHEATS",gold);
        for (const auto& item : kLauncherControls) control(item);

        label({42,536,448,25}, tr("集显推荐：2× 内部分辨率 · FXAA · 锁定 60 FPS",
              "Integrated graphics preset · 2× internal scale · FXAA · 60 FPS",
              "内蔵 GPU 推奨：内部倍率 2× · FXAA · 60 FPS 固定"), 12, muted, DT_LEFT, FW_NORMAL);
        const bool home_hint = model_.focused_control() == ControlId::LaunchGame &&
                               model_.status_banner_message().empty() && model_.hint_scroll_offset() == 0;
        label({370,594,348,25},home_hint ? tr("零动效静态漫画启动器","Static comic launcher","静止画コミックランチャー")
                                         : model_.visible_hint_window_text(),12,0xCBD5E1);
        label({370,618,348,22}, tr("Enter 确认 · Esc 退出 · 拖放 ISO / GCM",
              "Enter to select · Esc to exit · Drop ISO / GCM",
              "Enter で決定 · Esc で終了 · ISO / GCM をドロップ"), 11, muted);
    }

private:
    static constexpr unsigned ink = 0x090B12, white = 0xF8FAFC, gold = 0xFFE047;
    static constexpr unsigned cyan = 0x38BDF8, muted = 0x94A3B8;
    HDC dc_;
    const LauncherModel& model_;

    const char* tr(const char* zh, const char* en, const char* ja) const {
        return model_.pick_trilingual(zh,en,ja);
    }
    static COLORREF color(unsigned rgb) { return RGB(rgb >> 16, rgb >> 8, rgb); }
    void rect(LayoutRect r, unsigned fill) {
        RECT area{r.x,r.y,r.x+r.w,r.y+r.h};
        SetDCBrushColor(dc_,color(fill));
        FillRect(dc_,&area,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    }
    void gradient(LayoutRect r, unsigned left, unsigned right) {
        for (int i = 0; i < r.w; i += 4) {
            auto channel = [&](int shift) {
                int a = (left >> shift) & 255, b = (right >> shift) & 255;
                return a + (b-a)*i/r.w;
            };
            rect({r.x+i,r.y,std::min(4,r.w-i),r.h},
                 static_cast<unsigned>((channel(16)<<16) | (channel(8)<<8) | channel(0)));
        }
    }
    void box(LayoutRect r, unsigned fill, unsigned edge, int stroke = 2, int diameter = 12) {
        SelectObject(dc_,GetStockObject(DC_BRUSH));
        SetDCBrushColor(dc_,color(fill));
        HPEN pen = stroke ? CreatePen(PS_SOLID,stroke,color(edge)) : nullptr;
        HGDIOBJ old = SelectObject(dc_,pen ? static_cast<HGDIOBJ>(pen) : GetStockObject(NULL_PEN));
        RoundRect(dc_,r.x,r.y,r.x+r.w,r.y+r.h,diameter,diameter);
        SelectObject(dc_,old);
        if (pen) DeleteObject(pen);
    }
    void dots(int top, int bottom, int spacing, unsigned fill) {
        for (int y=top+2; y+3<bottom; y+=spacing)
            for (int x=2; x<1040; x+=spacing) rect({x,y,2,2},fill);
    }
    void polygon(std::initializer_list<POINT> points, unsigned fill, int stroke = 0) {
        SelectObject(dc_,GetStockObject(DC_BRUSH));
        SetDCBrushColor(dc_,color(fill));
        HPEN pen = stroke ? CreatePen(PS_SOLID,stroke,color(ink)) : nullptr;
        HGDIOBJ old = SelectObject(dc_,pen ? static_cast<HGDIOBJ>(pen) : GetStockObject(NULL_PEN));
        Polygon(dc_,points.begin(),static_cast<int>(points.size()));
        SelectObject(dc_,old);
        if (pen) DeleteObject(pen);
    }
    void label(LayoutRect r, const std::string& text, int size, unsigned fg, UINT align = DT_CENTER,
               int weight = FW_BOLD, const wchar_t* face = L"Microsoft YaHei UI", bool fit = false) {
        const auto wide = utf8_to_wide(text);
        const auto make_font = [&](int height) { return CreateFontW(-height,0,0,0,weight,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
                                 OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,face); };
        HFONT font = make_font(size);
        HGDIOBJ old = SelectObject(dc_,font);
        if (fit) {
            SIZE extent{};
            if (GetTextExtentPoint32W(dc_,wide.data(),static_cast<int>(wide.size()),&extent) && extent.cx > r.w) {
                SelectObject(dc_,old);
                DeleteObject(font);
                font = make_font(std::max(1, MulDiv(size,r.w,extent.cx)-1));
                SelectObject(dc_,font);
            }
        }
        SetTextColor(dc_,color(fg));
        RECT area{r.x,r.y,r.x+r.w,r.y+r.h};
        DrawTextW(dc_,wide.c_str(),-1,&area,align|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS);
        SelectObject(dc_,old);
        DeleteObject(font);
    }
    void badge(LayoutRect r, const std::string& text, unsigned fg) {
        box(r,ink,ink,0,8);
        label(r,text,12,fg);
    }
    void card(int x, int y, int h, const std::string& name, const char* subtitle, unsigned accent) {
        box({x+5,y+5,484,h},0x06080E,ink,0,20);
        box({x,y,484,h},0x1A2035,ink,3,20);
        box({x+2,y+2,480,40},0x232B47,ink,0,16);
        if (accent == gold) gradient({x+3,y+4,478,37},0x2A163B,0x5B1438);
        rect({x+2,y+41,480,3},accent);
        box({x+14,y+11,6,20},accent == cyan ? cyan : gold,ink,0,4);
        label({x+28,y+3,300,35},name,15,accent == gold ? gold : white,DT_LEFT);
        if (name != subtitle) label({x+302,y+3,166,35},subtitle,11,muted,DT_RIGHT);
    }
    void control(const ControlDesc& item) {
        const auto id = item.id;
        if (id == ControlId::IsoStatusBadge || id == ControlId::SweetModeBadge) return;
        const LayoutRect r = item.rect;
        const bool backend = id == ControlId::BackendVulkan || id == ControlId::BackendD3D11;
        const bool action = id == ControlId::LaunchGame || id == ControlId::SaveSettings || id == ControlId::ResetDefaults;
        const bool checked = model_.control_checked(id);
        unsigned fill = checked ? 0x132A24 : 0x111626;
        unsigned edge = checked ? 0x22C55E : 0x3B496B;
        unsigned fg = white;
        if ((backend && checked) || id == ControlId::BrowseIso || id == ControlId::SaveSettings) {
            fill = gold; edge = fg = ink;
        } else if (id == ControlId::LaunchGame) {
            fill = 0x00CCFA; edge = fg = ink;
        } else if (id == ControlId::ResetDefaults) {
            fill = 0x232B47; edge = ink;
        }
        const ControlState state = model_.control_state(id);
        if (state == ControlState::Focused) edge = white;
        if (state == ControlState::Hover) edge = cyan;
        if (state == ControlState::Pressed) { fill = ink; fg = edge = gold; }
        if (action) box({r.x+4,r.y+4,r.w,r.h},ink,ink,0,16);
        box(r,fill,edge,action ? 3 : 2,action ? 16 : 12);

        if ((fill == gold || id == ControlId::LaunchGame) && state != ControlState::Pressed) {
            const int saved = SaveDC(dc_);
            BeginPath(dc_);
            RoundRect(dc_,r.x+2,r.y+2,r.x+r.w-2,r.y+r.h-2,10,10);
            EndPath(dc_);
            SelectClipPath(dc_,RGN_AND);
            gradient(r,fill,fill == gold ? 0xF7BF18 : 0x0099EE);
            RestoreDC(dc_,saved);
        }
        if (const auto* cheat = cheat_control(id)) {
            label({r.x+15,r.y+4,r.w-48,20},model_.format_control_label(id),14,white,DT_LEFT);
            label({r.x+15,r.y+24,r.w-42,18},model_.config().language == GameLanguage::English ?
                  cheat->description : cheat->en,11,muted,DT_LEFT,FW_NORMAL);
            box({r.x+r.w-32,r.y+15,17,17},checked ? 0x22C55E : 0x1E293B,checked ? 0x22C55E : 0x64748B,1,6);
            if (checked) label({r.x+r.w-32,r.y+14,17,18},"✓",14,ink);
            return;
        }
        const std::string caption = model_.format_control_label(id);
        std::string value = model_.format_control_value(id);
        if (id == ControlId::BackendVulkan)
            label({42,r.y,124,r.h},tr("图形后端","Graphics API","描画 API"),13,0xCBD5E1,DT_LEFT);
        if (id >= ControlId::Resolution && id <= ControlId::AntiAliasing)
            label({42,r.y,124,r.h},caption,13,0xCBD5E1,DT_LEFT);
        if (id == ControlId::MasterVolume || id == ControlId::Language)
            label({550,r.y,96,r.h},caption,13,0xCBD5E1,DT_LEFT);
        if (id == ControlId::MasterVolume) {
            const int w = static_cast<int>(std::round((r.w-8) * model_.config().audio_volume));
            if (w > 0) box({r.x+4,r.y+4,w,r.h-8},gold,gold,0,8);
            // Keep the percentage legible on both sides of the fill boundary.
            label(r,value,14,white);
            const int saved = SaveDC(dc_);
            IntersectClipRect(dc_,r.x+4,r.y+4,r.x+4+w,r.y+r.h-4);
            label(r,value,14,ink);
            RestoreDC(dc_,saved);
            return;
        }
        if (id == ControlId::IsoPathBox && !model_.config().iso_path.empty()) {
            const auto pos = value.find_last_of("/\\");
            if (pos != std::string::npos) value.erase(0,pos+1);
        }
        std::string text = value.empty() ? caption : value;
        if (checked && !backend) text = "✓  " + text;
        if (id == ControlId::LaunchGame) text = "▶  " + caption + "  (HENSHIN-A-GO-GO!)";
        label({r.x+6,r.y,r.w-12,r.h},text,action ? 15 : 13,
              id == ControlId::EfbScale ? gold : fg, DT_CENTER, FW_BOLD, L"Microsoft YaHei UI", action);
    }
};


struct Win32LauncherHost {
    LauncherModel* model           = nullptr;
    HWND           hwnd            = nullptr;
    uint32_t       dpi             = kBaseDpi;
    bool           dragging_volume = false;
    bool           tracking_mouse  = false;

    void sync_window_title() const {
        if (!hwnd || !model) return;
        const std::wstring title = utf8_to_wide(model->format_window_title());
        SetWindowTextW(hwnd, title.c_str());
    }

    void map_client_to_logical(int cx, int cy, int32_t& out_lx, int32_t& out_ly) const noexcept {
        RECT cr{};
        GetClientRect(hwnd, &cr);
        const int cw = std::max<int>(1, cr.right - cr.left);
        const int ch = std::max<int>(1, cr.bottom - cr.top);
        out_lx = static_cast<int32_t>((static_cast<int64_t>(cx) * kCanvasWidth) / cw);
        out_ly = static_cast<int32_t>((static_cast<int64_t>(cy) * kCanvasHeight) / ch);
    }

    void browse_iso_dialog() {
        std::array<wchar_t, 1024> file_buf{};
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner   = hwnd;
        ofn.lpstrFilter = L"GameCube ISO/GCM (*.iso;*.gcm)\0*.iso;*.gcm\0All Files (*.*)\0*.*\0";
        ofn.lpstrFile   = file_buf.data();
        ofn.nMaxFile    = static_cast<DWORD>(file_buf.size());
        ofn.Flags       = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
        if (GetOpenFileNameW(&ofn)) {
            const std::string utf8_path = wide_to_utf8(file_buf.data());
            model->handle_dropped_file(utf8_path);
        }
    }

    void paint(HDC target_dc) const {
        RECT client_rc{};
        GetClientRect(hwnd, &client_rc);
        const int cw = std::max<int>(1, client_rc.right - client_rc.left);
        const int ch = std::max<int>(1, client_rc.bottom - client_rc.top);
        paint_dims(target_dc, cw, ch);
    }

    // Native physical-pixel rendering: directly renders at (cw, ch) with scaled fonts/strokes
    // and blits 1:1 via BitBlt (zero blurry StretchBlt upscaling at high DPI, zero motion).
    void paint_dims(HDC target_dc, int cw, int ch) const {
        HDC dc = CreateCompatibleDC(target_dc);
        HBITMAP buffer = CreateCompatibleBitmap(target_dc,cw,ch);
        if (!dc || !buffer) {
            if (dc) DeleteDC(dc);
            if (buffer) DeleteObject(buffer);
            return;
        }
        HGDIOBJ previous = SelectObject(dc,buffer);
        const int saved = SaveDC(dc);
        SetMapMode(dc,MM_ANISOTROPIC);
        SetWindowExtEx(dc,kCanvasWidth,kCanvasHeight,nullptr);
        SetViewportExtEx(dc,cw,ch,nullptr);
        SetBkMode(dc,TRANSPARENT);
        ComicCanvas(dc,*model).draw();
        RestoreDC(dc,saved);
        BitBlt(target_dc,0,0,cw,ch,dc,0,0,SRCCOPY);
        SelectObject(dc,previous);
        DeleteObject(buffer);
        DeleteDC(dc);
    }
};

LRESULT CALLBACK launcher_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* host = reinterpret_cast<Win32LauncherHost*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_NCCREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return TRUE;
        }
        case WM_ERASEBKGND:
            return 1; // Double-buffered WM_PAINT handles full surface
        case WM_DPICHANGED: {
            if (host && host->model) {
                const uint32_t new_dpi = DpiMetrics::clamp_dpi(static_cast<uint32_t>(HIWORD(wp)));
                host->dpi = new_dpi;
                host->model->set_dpi(new_dpi);
                const auto* suggested = reinterpret_cast<const RECT*>(lp);
                if (suggested) {
                    SetWindowPos(
                        hwnd,
                        nullptr,
                        suggested->left,
                        suggested->top,
                        suggested->right - suggested->left,
                        suggested->bottom - suggested->top,
                        SWP_NOZORDER | SWP_NOACTIVATE
                    );
                }
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            if (host) {
                host->paint(hdc);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_DROPFILES: {
            HDROP hdrop = reinterpret_cast<HDROP>(wp);
            if (host && host->model && hdrop) {
                const UINT len = DragQueryFileW(hdrop, 0u, nullptr, 0u);
                if (len > 0u) {
                    std::wstring wpath(static_cast<size_t>(len) + 1u, L'\0');
                    const UINT copied = DragQueryFileW(hdrop, 0u, wpath.data(), static_cast<UINT>(wpath.size()));
                    wpath.resize(static_cast<size_t>(copied));
                    host->model->handle_dropped_file(wide_to_utf8(wpath));
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            }
            if (hdrop) {
                DragFinish(hdrop);
            }
            return 0;
        }
        case WM_MOUSEWHEEL: {
            if (!host || !host->model) break;
            const int wheel_delta = GET_WHEEL_DELTA_WPARAM(wp);
            const auto hovered = host->model->hovered_control();
            if (hovered.has_value() && *hovered == ControlId::MasterVolume) {
                host->model->adjust_volume_step(wheel_delta > 0 ? 1 : -1);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (host->model->scroll_hint_by_wheel(wheel_delta)) {
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_MOUSEMOVE: {
            if (!host || !host->model) break;
            if (!host->tracking_mouse) {
                TRACKMOUSEEVENT tme{};
                tme.cbSize = sizeof(tme);
                tme.dwFlags = TME_LEAVE;
                tme.hwndTrack = hwnd;
                if (TrackMouseEvent(&tme)) {
                    host->tracking_mouse = true;
                }
            }
            int32_t lx = 0, ly = 0;
            host->map_client_to_logical(GET_X_LPARAM(lp), GET_Y_LPARAM(lp), lx, ly);
            if (host->dragging_volume) {
                host->model->set_volume_from_logical_x(lx);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            const auto hit = LauncherModel::hit_test(lx, ly);
            if (hit != host->model->hovered_control()) {
                host->model->set_hovered_control(hit);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_MOUSELEAVE: {
            if (host && host->model) {
                host->tracking_mouse = false;
                if (host->model->hovered_control().has_value()) {
                    host->model->set_hovered_control(std::nullopt);
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            }
            return 0;
        }
        case WM_LBUTTONDOWN: {
            if (!host || !host->model) break;
            int32_t lx = 0, ly = 0;
            host->map_client_to_logical(GET_X_LPARAM(lp), GET_Y_LPARAM(lp), lx, ly);
            const auto hit = LauncherModel::hit_test(lx, ly);
            host->model->set_pressed_control(hit);
            if (hit.has_value()) {
                if (LauncherModel::is_focusable(*hit)) {
                    host->model->set_focused_control(*hit);
                }
                if (*hit == ControlId::MasterVolume) {
                    host->dragging_volume = true;
                    SetCapture(hwnd);
                    host->model->set_volume_from_logical_x(lx);
                }
            }
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_LBUTTONUP: {
            if (!host || !host->model) break;
            if (host->dragging_volume) {
                host->dragging_volume = false;
                ReleaseCapture();
            }
            int32_t lx = 0, ly = 0;
            host->map_client_to_logical(GET_X_LPARAM(lp), GET_Y_LPARAM(lp), lx, ly);
            const auto hit = LauncherModel::hit_test(lx, ly);
            const auto pressed = host->model->pressed_control();
            host->model->set_pressed_control(std::nullopt);
            if (hit.has_value() && pressed.has_value() && *hit == *pressed && *hit != ControlId::MasterVolume) {
                const LauncherCommand cmd = host->model->activate_control(*hit);
                if (*hit == ControlId::Language) {
                    host->sync_window_title();
                }
                if (cmd == LauncherCommand::BrowseIso) {
                    host->browse_iso_dialog();
                } else if (cmd == LauncherCommand::LaunchGame) {
                    DestroyWindow(hwnd);
                    return 0;
                }
            }
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_KEYDOWN: {
            if (!host || !host->model) break;
            const bool ctrl_down  = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            const bool shift_down = (GetKeyState(VK_SHIFT) & 0x8000) != 0;

            if (ctrl_down && (wp == 'S' || wp == 's')) {
                (void)host->model->handle_shortcut(LauncherShortcut::CtrlS);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (wp == VK_F5) {
                (void)host->model->handle_shortcut(LauncherShortcut::F5);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (wp == VK_ESCAPE) {
                (void)host->model->handle_shortcut(LauncherShortcut::Escape);
                DestroyWindow(hwnd);
                return 0;
            }
            if (wp == VK_TAB) {
                host->model->navigate_focus(shift_down ? FocusNavDirection::Prev : FocusNavDirection::Next);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (wp == VK_HOME) {
                host->model->navigate_focus(FocusNavDirection::First);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (wp == VK_END) {
                host->model->navigate_focus(FocusNavDirection::Last);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (host->model->focused_control() == ControlId::MasterVolume) {
                if (wp == VK_LEFT || wp == VK_OEM_MINUS || wp == VK_SUBTRACT) {
                    host->model->adjust_volume_step(-1);
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
                if (wp == VK_RIGHT || wp == VK_OEM_PLUS || wp == VK_ADD) {
                    host->model->adjust_volume_step(1);
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
            }
            if (wp == VK_UP) {
                host->model->navigate_focus(FocusNavDirection::Up);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (wp == VK_DOWN) {
                host->model->navigate_focus(FocusNavDirection::Down);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (wp == VK_LEFT) {
                host->model->navigate_focus(FocusNavDirection::Left);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (wp == VK_RIGHT) {
                host->model->navigate_focus(FocusNavDirection::Right);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (wp == VK_PRIOR) {
                if (host->model->scroll_hint_steps(-1)) {
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                return 0;
            }
            if (wp == VK_NEXT) {
                if (host->model->scroll_hint_steps(1)) {
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                return 0;
            }
            if (wp == VK_RETURN || wp == VK_SPACE) {
                const ControlId target = host->model->focused_control();
                const LauncherCommand cmd = host->model->activate_control(target);
                if (target == ControlId::Language) {
                    host->sync_window_title();
                }
                if (cmd == LauncherCommand::BrowseIso) {
                    host->browse_iso_dialog();
                } else if (cmd == LauncherCommand::LaunchGame) {
                    DestroyWindow(hwnd);
                    return 0;
                }
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            break;
        }
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

bool run_static_launcher(
    RuntimeConfig& io_config,
    bool& out_launch_requested,
    const std::string& config_path
) {
    out_launch_requested = false;
    enable_per_monitor_dpi_awareness();

    LauncherModel model(config_path);
    model.set_config(io_config);

    Win32LauncherHost host{};
    host.model = &model;
    host.dpi = query_window_dpi(nullptr);
    model.set_dpi(host.dpi);

    const HINSTANCE hinst = GetModuleHandleW(nullptr);
    constexpr wchar_t kClassName[] = L"VjStaticComicLauncherClass";

    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(wc);
    wc.style         = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc   = launcher_wnd_proc;
    wc.hInstance     = hinst;
    wc.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kClassName;
    RegisterClassExW(&wc);

    constexpr DWORD kStyle = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    constexpr DWORD kExStyle = WS_EX_ACCEPTFILES;
    const DpiMetrics metrics = DpiMetrics::from_dpi(host.dpi);
    RECT wr{0, 0, metrics.canvas_width_px(), metrics.canvas_height_px()};
    adjust_window_rect_for_dpi(wr, kStyle, kExStyle, host.dpi);

    const std::wstring wtitle = utf8_to_wide(model.format_window_title());
    HWND hwnd = CreateWindowExW(
        kExStyle,
        kClassName,
        wtitle.c_str(),
        kStyle,
        CW_USEDEFAULT, CW_USEDEFAULT,
        wr.right - wr.left,
        wr.bottom - wr.top,
        nullptr, nullptr, hinst, &host
    );
    if (!hwnd) {
        UnregisterClassW(kClassName, hinst);
        return false;
    }

    host.hwnd = hwnd;
    // Re-query per-monitor DPI via GetDpiForWindow once HWND exists and snap size if needed.
    const uint32_t actual_dpi = query_window_dpi(hwnd);
    if (actual_dpi != host.dpi) {
        host.dpi = actual_dpi;
        model.set_dpi(actual_dpi);
        const DpiMetrics actual_metrics = DpiMetrics::from_dpi(actual_dpi);
        RECT adj{0, 0, actual_metrics.canvas_width_px(), actual_metrics.canvas_height_px()};
        adjust_window_rect_for_dpi(adj, kStyle, kExStyle, actual_dpi);
        SetWindowPos(
            hwnd,
            nullptr,
            0, 0,
            adj.right - adj.left,
            adj.bottom - adj.top,
            SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE
        );
    }

    DragAcceptFiles(hwnd, TRUE);
    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    UnregisterClassW(kClassName, hinst);
    io_config = model.config();
    out_launch_requested = model.launch_requested();
    return out_launch_requested;
}

bool dump_static_launcher_bmp(
    const RuntimeConfig& config,
    const std::string& out_bmp_path,
    const std::string& config_path
) {
    if (out_bmp_path.empty()) return false;
    LauncherModel model(config_path);
    model.set_config(config);
    Win32LauncherHost host{};
    host.model = &model;
    host.dpi = kBaseDpi;
    model.set_dpi(kBaseDpi);

    HDC screen_dc = GetDC(nullptr);
    HDC dib_dc = CreateCompatibleDC(screen_dc);
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = kCanvasWidth;
    bmi.bmiHeader.biHeight      = kCanvasHeight; // bottom-up standard 24-bit BMP
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 24;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HBITMAP dib_bmp = CreateDIBSection(dib_dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!dib_bmp || !bits) {
        if (dib_bmp) DeleteObject(dib_bmp);
        DeleteDC(dib_dc);
        ReleaseDC(nullptr, screen_dc);
        return false;
    }
    HGDIOBJ old = SelectObject(dib_dc, dib_bmp);
    host.paint_dims(dib_dc, kCanvasWidth, kCanvasHeight);
    GdiFlush();

    const uint32_t row_stride = ((static_cast<uint32_t>(kCanvasWidth) * 3u + 3u) & ~3u);
    const uint32_t img_bytes = row_stride * static_cast<uint32_t>(kCanvasHeight);
    const uint32_t file_bytes = 54u + img_bytes;

    std::ofstream f(out_bmp_path, std::ios::binary | std::ios::trunc);
    if (!f) {
        SelectObject(dib_dc, old);
        DeleteObject(dib_bmp);
        DeleteDC(dib_dc);
        ReleaseDC(nullptr, screen_dc);
        return false;
    }

    BITMAPFILEHEADER bfh{};
    bfh.bfType    = 0x4D42;
    bfh.bfSize    = file_bytes;
    bfh.bfOffBits = 54u;
    f.write(reinterpret_cast<const char*>(&bfh), sizeof(bfh));
    f.write(reinterpret_cast<const char*>(&bmi.bmiHeader), sizeof(bmi.bmiHeader));
    f.write(static_cast<const char*>(bits), static_cast<std::streamsize>(img_bytes));

    SelectObject(dib_dc, old);
    DeleteObject(dib_bmp);
    DeleteDC(dib_dc);
    ReleaseDC(nullptr, screen_dc);
    return f.good();
}

#else

bool run_static_launcher(
    RuntimeConfig& io_config,
    bool& out_launch_requested,
    const std::string& config_path
) {
    (void)io_config;
    (void)config_path;
    out_launch_requested = false;
    return false;
}

bool dump_static_launcher_bmp(
    const RuntimeConfig& config,
    const std::string& out_bmp_path,
    const std::string& config_path
) {
    (void)config;
    (void)out_bmp_path;
    (void)config_path;
    return false;
}

#endif

} // namespace vj::launcher
