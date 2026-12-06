#include "vj_v15_pc_hotspot_profiler.hpp"
#include "vj_runtime_host.hpp"
#include "vj_tas_movie_dtm_codec.hpp"

#include "ngc_logger.hpp"
#ifdef VJ_HAS_GFX
#include "vj_gx_pixel_fmt_transcoder.hpp"
#endif

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <utility>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <thread>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <mmsystem.h>
#endif

namespace fs = std::filesystem;

namespace vj::runtime {

namespace {

void write_le16(uint8_t* dst, uint16_t v) noexcept {
    dst[0] = static_cast<uint8_t>(v & 0xFFu);
    dst[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
}

void write_le32(uint8_t* dst, uint32_t v) noexcept {
    dst[0] = static_cast<uint8_t>(v & 0xFFu);
    dst[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
    dst[2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
    dst[3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
}

const char* step_status_name(StepStatus s) noexcept {
    switch (s) {
        case StepStatus::Ok:                 return "ok";
        case StepStatus::HaltedReturnToZero: return "halted_return_to_zero";
        case StepStatus::UnsupportedOpcode:  return "unsupported_opcode";
        case StepStatus::InvalidPc:          return "invalid_pc";
        case StepStatus::HookHandled:        return "hook_handled";
        case StepStatus::FrameYield:         return "frame_yield";
        case StepStatus::ThreadYield:        return "thread_yield";
        case StepStatus::Stopped:            return "stopped";
        case StepStatus::PanicHalted:        return "panic_halted";
        default:                             return "unknown";
    }
}

} // namespace

void GvfjStageCheats::on_field(Memory& mem, const RuntimeConfig& cfg, bool mounted_revival) {
    const auto prior_tick = std::exchange(previous_tick_, std::nullopt);
    if (!mounted_revival || !(cfg.cheat_god_mode || cfg.cheat_infinite_energy ||
                              cfg.cheat_infinite_credits || cfg.cheat_unlock_all)) return;

    // Fixed BSS objects materialized by guest initialization at 800E2034 and 80003454.
    // Pinning both identities also excludes MEM1 aliases and valid-looking stale heap pointers.
    constexpr uint32_t sys = 0x8026FB80u;
    constexpr uint32_t joe = 0x802C7100u;
    if (mem.read_u32(kW7AnchorGSysPtrAddr) != sys || mem.read_u32(sys + 0x1DF0) != joe) return;
    const auto live_pointer = [](uint32_t p) {
        return (p & 3u) == 0 && p >= kGcRamBase && p <= kGcRamBase + kGcRamSize - 4u;
    };
    const uint16_t room = mem.read_u16(sys + 0xCB0);
    if (room != mem.read_u16(sys + 0xD8) || !live_pointer(mem.read_u32(sys + 0xCB4)) ||
        !live_pointer(mem.read_u32(joe + 0x84)) || !(mem.read_u32(sys + 0xA8C) & 0x00100000u)) return;

    // Guest stage tick at 800D9370 stops in pause/menu. VI alone continues there.
    const uint32_t tick = mem.read_u32(sys + 0xDC);
    const uint16_t prior_room = std::exchange(previous_room_, room);
    previous_tick_ = tick;
    if (!prior_tick || tick == 0 || tick != *prior_tick + 1u || room != prior_room) return;

    if (cfg.cheat_god_mode) {
        const uint16_t max_hp = mem.read_u16(sys + 0xEE);
        if (max_hp && max_hp <= 0x7FFFu) mem.write_u16(sys + 0xEC, max_hp);
    }
    if (cfg.cheat_infinite_energy) {
        const uint16_t capacity = mem.read_u16(sys + 0xEA);
        if (capacity >= 500 && capacity <= 1500) mem.write_u16(sys + 0xE8, capacity);
    }
    if (cfg.cheat_infinite_credits) {
        mem.write_u32(sys + 0x100, 999999u);
        mem.write_u16(sys + 0xFA, 99u);
    }
    if (cfg.cheat_unlock_all) {
        // Guest clear rewards at 80182860..801828E4: modes, characters,
        // costumes and four character clears. Sweet is available on a fresh disc.
        constexpr uint32_t unlock_mask = 0x000FF707u;
        const uint32_t flags = mem.read_u32(sys + kW7GSysOffDifficultyFlags);
        mem.write_u32(sys + kW7GSysOffDifficultyFlags, flags | unlock_mask);
    }
}

VjRuntimeHost::VjRuntimeHost()
    : adapter_(vj::make_gvfj08_adapter()),
      hle_(iso_, audio_, pads_),
      fb_rgba_(static_cast<size_t>(kDefaultFbWidth) * kDefaultFbHeight * 4u, 0u) {
    for (uint32_t i = 0; i < 4u; ++i) {
        pads_[i].port = i;
    }
#ifdef _WIN32
    wchar_t trace_path[32768]{};
    const auto length = GetEnvironmentVariableW(L"VJ_AUDIO_TRACE", trace_path, 32768);
    if (length && length < 32768) {
        const fs::path path(trace_path);
        audio_trace_.open(path);
        audio_trace_pcm_.open(fs::path(path).concat(L".pcm"), std::ios::binary);
        audio_trace_ << "vi,rate,writes,latches,dma_frames,voices,queued,submitted,underruns,drops,starts\n";
    }
    perf_trace_enabled_ = (GetEnvironmentVariableA("VJ_PERF_TRACE", nullptr, 0u) > 0u);
#endif
    audio_.set_headless(headless_);
    hle_.set_aspect_mode(aspect_mode_);
    hle_.set_input_mapper(&input_mapper_);
    hle_.set_h4m_player(&h4m_player_);
    hle_.set_h4m_frame_callback([this](uint32_t w, uint32_t h, const std::vector<uint8_t>& rgba, bool display_as_43) {
        if (w == 0u || h == 0u || rgba.empty()) return;
        has_live_game_xfb_     = true;
        last_frame_was_h4m_43_ = display_as_43;
        fb_width_              = w;
        fb_height_             = h;
        fb_rgba_               = rgba;
        fb_readback_dirty_      = false;
        present_xfb_to_gfx_backend(w, h, rgba.data(), display_as_43);
    });
    // Default region profile matches verified GVFJ08 Rev 0 until mcp_boot() inspects the mounted disc
    DiscFingerprint default_fp{};
    default_fp.game_id    = "GVFJ08";
    default_fp.revision   = 0u;
    default_fp.bi2_region = 0u;
    default_fp.text_size  = kGvfj08Rev0ExpectedTextSpan;
    region_profile_       = resolve_region_compat(default_fp);
#ifdef VJ_HAS_GFX
    mem_.set_fifo_callback([this](const uint8_t* data, size_t size) {
        if (perf_trace_enabled_) {
            const auto t0 = std::chrono::steady_clock::now();
            gx_decoder_.push_fifo_bytes(data, size, mem_);
            prof_fifo_ns_ += static_cast<uint64_t>(
                std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count());
        } else {
            gx_decoder_.push_fifo_bytes(data, size, mem_);
        }
    });
    hle_.set_gx_load_tex_callback([this](uint32_t map_id, const GxBoundTexture& tex) {
        if (perf_trace_enabled_) {
            const auto t0 = std::chrono::steady_clock::now();
            gx_decoder_.set_bound_texture(
                map_id, tex.image_va, tex.width, tex.height, tex.format,
                tex.wrap_s, tex.wrap_t, tex.tlut, mem_);
            prof_tex_bind_ns_ += static_cast<uint64_t>(
                std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count());
            prof_tex_bind_calls_ += 1u;
        } else {
            gx_decoder_.set_bound_texture(
                map_id, tex.image_va, tex.width, tex.height, tex.format,
                tex.wrap_s, tex.wrap_t, tex.tlut, mem_);
        }
    });
    hle_.set_gx_load_tlut_callback([this](uint32_t tlut_name, uint32_t data_vaddr, uint32_t format, uint16_t num_entries) {
        gx_decoder_.set_tlut_slot(tlut_name, data_vaddr, format, num_entries, &mem_);
    });
    hle_.set_gx_tex_coord_scale_callback([this](uint32_t coord, bool enabled, uint16_t s_scale, uint16_t t_scale) {
        gx_decoder_.set_tex_coord_scale_manual(coord, enabled, s_scale, t_scale);
    });
    hle_.set_gx_copy_disp_callback([this](const ViState& vi, bool clear_efb) {
        flush_gx_frame_to_gfx_backend(vi);
        if (clear_efb && gx_decoder_.color_update_enabled()) {
            cleared_efb_rect_ = gx_decoder_.disp_copy_src();
            cleared_efb_rgb_ = vi.copy_clear_rgba;
        }
    });
    hle_.set_gx_copy_tex_callback([this](uint32_t dest_vaddr, const GxTexCopyParams& params, bool clear) {
        handle_gx_copy_tex(dest_vaddr, params, clear);
    });
#ifdef VJ_HAS_L10N
    l10n_tracker_.set_overlay_config(adapter_.localization);
        mes_tex_replacer_.set_rasterizer([](const vj::VjV11LocalizedTextureSpec& sp,
                                            uint32_t tex_w, uint32_t tex_h,
                                            std::vector<uint8_t>& out_rgba8) -> bool {
            uint32_t line_count = 1u;
            for (char ch : sp.translated_utf8) {
                if (ch == '\n') ++line_count;
            }
            const int per_line_h = static_cast<int>((tex_h > 6u ? (tex_h - 6u) : tex_h) / line_count);
            vj::l10n::ComicTextStyle style{};
            style.max_width_px    = static_cast<int>(tex_w > 8u ? (tex_w - 8u) : tex_w);
            style.max_height_px   = static_cast<int>(tex_h > 4u ? (tex_h - 4u) : tex_h);
            style.fill_rgba       = sp.fill_rgba;
            style.bake_fill_color = false;
            vj::l10n::RasterizedText bmp{};
            int try_px = (std::max)(11, (std::min)(24, per_line_h - 3));
            bool ok = false;
            for (; try_px >= 10; try_px -= 2) {
                style.pixel_height = try_px;
                style.outline_px   = (try_px >= 18) ? static_cast<int>(sp.ink_outline_px) : 1;
                bmp = {};
                if (vj::l10n::rasterize_utf8_text_rgba8(sp.translated_utf8, style, bmp) &&
                    bmp.width > 0 && bmp.height > 0 && !bmp.rgba8.empty()) {
                    ok = true;
                    if (static_cast<uint32_t>(bmp.width) <= (tex_w > 6u ? tex_w - 6u : tex_w) &&
                        static_cast<uint32_t>(bmp.height) <= (tex_h > 4u ? tex_h - 4u : tex_h)) {
                        break;
                    }
                }
            }
            if (!ok) return false;
            out_rgba8.assign(static_cast<size_t>(tex_w) * tex_h * 4u, 0u);
            // Preserve the original dark-brown semi-transparent caption backdrop on wide dialogue boxes
            if (tex_w >= 160u && tex_h >= 24u) {
                for (size_t i = 0u; i < static_cast<size_t>(tex_w) * tex_h; ++i) {
                    out_rgba8[i * 4u + 0u] = 44u;
                    out_rgba8[i * 4u + 1u] = 24u;
                    out_rgba8[i * 4u + 2u] = 20u;
                    out_rgba8[i * 4u + 3u] = 215u;
                }
            }
            const uint32_t copy_w = (std::min)(tex_w, static_cast<uint32_t>(bmp.width));
            const uint32_t copy_h = (std::min)(tex_h, static_cast<uint32_t>(bmp.height));
            const uint32_t dst_x0 = (tex_w > copy_w) ? ((std::min)(6u, (tex_w - copy_w) / 2u)) : 0u;
            const uint32_t dst_y0 = (tex_h > copy_h) ? ((tex_h - copy_h) / 2u) : 0u;
            for (uint32_t y = 0u; y < copy_h; ++y) {
                const uint8_t* src_row = bmp.rgba8.data() + static_cast<size_t>(y) * bmp.width * 4u;
                uint8_t* dst_row = out_rgba8.data() + (static_cast<size_t>(dst_y0 + y) * tex_w + dst_x0) * 4u;
                for (uint32_t x = 0u; x < copy_w; ++x) {
                    const uint8_t sa = src_row[x * 4u + 3u];
                    if (sa == 0u) continue;
                    const uint32_t inv_a = 255u - sa;
                    dst_row[x * 4u + 0u] = static_cast<uint8_t>((src_row[x * 4u + 0u] * sa + dst_row[x * 4u + 0u] * inv_a) / 255u);
                    dst_row[x * 4u + 1u] = static_cast<uint8_t>((src_row[x * 4u + 1u] * sa + dst_row[x * 4u + 1u] * inv_a) / 255u);
                    dst_row[x * 4u + 2u] = static_cast<uint8_t>((src_row[x * 4u + 2u] * sa + dst_row[x * 4u + 2u] * inv_a) / 255u);
                    dst_row[x * 4u + 3u] = static_cast<uint8_t>((std::min)(255u, static_cast<uint32_t>(sa) + (dst_row[x * 4u + 3u] * inv_a) / 255u));
                }
            }
            return true;
        });
    hle_.set_font_translate_callback([this](const std::string& utf8_source) -> std::string {
        ensure_l10n_loaded();
        if (!l10n_dict_loaded_ || gfx_cfg_.language == vj::GameLanguage::Japanese || !gfx_cfg_.enable_hd_chinese_font) {
            return {};
        }
        const auto entry = l10n_dict_.lookup_entry_text(utf8_source);
        if (!entry.text.empty() && entry.text != utf8_source) {
            return entry.text;
        }
        return {};
    });
    hle_.set_font_draw_callback([this](const std::string& utf8_text, uint32_t /*str_va*/, uint32_t /*image_va*/) {
        if (utf8_text.empty()) return;
        // Skip boot-time fatal hardware error message pre-caching
        if (utf8_text.find("エラー") != std::string::npos ||
            utf8_text.find("パワーボタン") != std::string::npos ||
            utf8_text.find("取扱説明書") != std::string::npos ||
            utf8_text.find("ディスクカバー") != std::string::npos ||
            utf8_text.find("このディスクは") != std::string::npos ||
            utf8_text.find("セットしてください") != std::string::npos ||
            utf8_text.find("読めませんでした") != std::string::npos) {
            return;
        }
        for (auto& entry : active_font_lines_) {
            if (entry.text == utf8_text) {
                entry.last_frame = frame_count_;
                return;
            }
        }
        if (active_font_lines_.size() >= 6u) {
            active_font_lines_.erase(active_font_lines_.begin());
        }
        active_font_lines_.push_back(ObservedFontLine{utf8_text, frame_count_});
    });
#endif
#endif
#ifdef VJ_HAS_GFX
    hle_.set_gx_retrace_presenter([this](const ViState& vi) {
        const bool prior_output = std::exchange(gx_presented_this_frame_, false);
        if (gx_decoder_.has_pending_draws()) {
            flush_gx_frame_to_gfx_backend(vi);
        }
        return std::exchange(gx_presented_this_frame_, false) || prior_output;
    });
#endif
    hle_.set_retrace_callback([this](const ViState& vi, const std::vector<uint8_t>& rgba, bool has_live) {
        stage_cheats_.on_field(mem_, gfx_cfg_, dol_loaded_ && iso_.game_id() == "GVFJ08" && iso_.revision() == 0u);
        if (has_live) {
            fb_rgba_ = rgba;
            has_live_game_xfb_ = true;
            fb_width_  = vi.fb_width;
            fb_height_ = vi.xfb_height;
            fb_readback_dirty_ = false;
            present_xfb_to_gfx_backend(vi.fb_width, vi.xfb_height, fb_rgba_.data());
        }
    });
#ifdef VJ_HAS_GFX
    gfx_cfg_ = vj::RuntimeConfig{};
    gfx_cfg_.backend               = vj::GraphicsBackend::Vulkan13;
    gfx_cfg_.aspect_ratio          = aspect_mode_;
    gfx_cfg_.internal_scale_factor = 1u;
    gfx_cfg_.render_width          = 640u;
    gfx_cfg_.render_height         = 480u;
    gfx_cfg_.msaa_mode             = vj::AntiAliasingMode::Off;
    gfx_cfg_.enable_fxaa           = false;
    gfx_cfg_.vsync                 = false;
    gfx_cfg_.window_mode           = vj::WindowMode::Windowed;
#endif
    // Defer GPU backend creation until set_headless/set_gfx_config/set_aspect_mode complete.
    render_diagnostic_xfb(false);
}

VjRuntimeHost::~VjRuntimeHost() {
    audio_.shutdown_output();
#ifdef VJ_HAS_GFX
    if (gfx_host_) {
        gfx_host_->shutdown();
        gfx_host_.reset();
    }
#endif
}

void VjRuntimeHost::set_headless(bool headless) noexcept {
    headless_ = headless;
    audio_.set_headless(headless);
}

void VjRuntimeHost::set_aspect_mode(ngc::AspectRatioMode mode) noexcept {
    aspect_mode_ = mode;
    hle_.set_aspect_mode(mode);
#ifdef VJ_HAS_GFX
    gfx_cfg_.aspect_ratio = mode;
    const uint32_t scale = (std::max)(1u, (std::min)(6u, gfx_cfg_.internal_scale_factor));
    gfx_cfg_.render_height = 480u * scale;
    if (mode == ngc::AspectRatioMode::Original_4_3) {
        gfx_cfg_.render_width = 640u * scale;
    } else if (mode == ngc::AspectRatioMode::Ultrawide_21_9) {
        gfx_cfg_.render_width = 1120u * scale;
    } else {
        gfx_cfg_.render_width = 854u * scale;
    }
#endif
    if (dol_loaded_) {
        (void)apply_card1_widescreen_patch();
    }
}

void VjRuntimeHost::set_gfx_config(const vj::RuntimeConfig& cfg) noexcept {
    gfx_cfg_ = cfg;
#ifdef VJ_HAS_GFX
    gfx_cfg_.internal_scale_factor = (std::max)(1u, (std::min)(6u, gfx_cfg_.internal_scale_factor));
#endif
    audio_.set_volume(cfg.audio_volume);
    audio_.set_muted(cfg.audio_muted);
    configure_input_from_config(cfg);
    set_aspect_mode(cfg.aspect_ratio);
}

RegionCompatProfile VjRuntimeHost::apply_region_fingerprint(const DiscFingerprint& fp) {
    region_profile_ = resolve_region_compat(fp);
    adapter_        = sanitize_adapter_for_region(vj::make_gvfj08_adapter(), region_profile_);
    return region_profile_;
}

void VjRuntimeHost::configure_input_from_config(const vj::RuntimeConfig& cfg) noexcept {
    input_mapper_.configure_from_runtime_config(cfg);
}

void VjRuntimeHost::set_desktop_input_sample(
    uint32_t port,
    const XInputSample& xinput,
    const KeyboardSample& keyboard
) noexcept {
    hle_.set_live_input_sample(port, xinput, keyboard);
}

#ifdef VJ_HAS_L10N
void VjRuntimeHost::set_overlay_scope_enabled(vj::l10n::OverlayScope scope, bool enabled) noexcept {
    l10n_tracker_.set_scope_enabled(scope, enabled);
}

bool VjRuntimeHost::is_overlay_scope_enabled(vj::l10n::OverlayScope scope) const noexcept {
    return l10n_tracker_.is_scope_enabled(scope);
}

void VjRuntimeHost::set_active_dialogue_script(uint32_t guest_ptr, std::string_view utf8_script) {
    dialogue_paginator_.update_active_pointer(guest_ptr, utf8_script, 40u);
}

bool VjRuntimeHost::advance_active_dialogue_page() noexcept {
    return dialogue_paginator_.confirm_input();
}
#endif

void VjRuntimeHost::set_backend(vj::GraphicsBackend backend) noexcept {
#ifdef VJ_HAS_GFX
    gfx_cfg_.backend = backend;
#else
    (void)backend;
#endif
}

uint32_t VjRuntimeHost::apply_card1_widescreen_patch() {
    if (!region_profile_.allow_static_text_hooks) {
        return 0u;
    }
    const float target_aspect = ngc::resolve_target_aspect_ratio(aspect_mode_);
    const auto data_anchors = vj::make_gvfj08_data_anchors();
    const uint32_t addrs[2] = {
        data_anchors.persp_aspect_main_va,
        data_anchors.persp_aspect_light_va
    };
    uint32_t patched = 0u;
    for (const uint32_t va : addrs) {
        if (!mem_.is_valid_range(va, 4u)) continue;
        const float cur = mem_.read_f32(va);
        if (std::isfinite(cur) && cur >= 1.0f && cur <= 4.0f) {
            if (mem_.write_f32(va, target_aspect)) {
                patched += 1u;
            }
        }
    }
    return patched;
}

std::string VjRuntimeHost::find_re_data_file(const std::string& filename) {
    std::error_code ec;
    fs::path cur = fs::current_path(ec);
    for (int depth = 0; depth < 5 && !cur.empty(); ++depth) {
        const fs::path cand = cur / "re_data" / filename;
        if (fs::exists(cand, ec)) {
            return cand.string();
        }
        if (!cur.has_parent_path() || cur.parent_path() == cur) break;
        cur = cur.parent_path();
    }
    return "";
}

void VjRuntimeHost::register_sdk_hle_hooks() {
    interp_.clear_hooks();
    const uint32_t arena_lo = (dol_info_.bss_addr + dol_info_.bss_size + 0x1Fu) & ~0x1Fu;
    const uint32_t arena_hi = (dol_info_.arena_hi > arena_lo) ? dol_info_.arena_hi : 0x817B0000u;
    hle_.reset(arena_lo, arena_hi);
    hle_.set_aspect_mode(aspect_mode_);

    // 1. Register verified GVFJ08 anchor entries from include/vj_game_adapter.hpp
    if (iso_.game_id() != "GVFJ08" || iso_.revision() != 0u) return;
    const size_t anchor_count = hle_.register_anchors(interp_, vj::make_gvfj08_sdk_anchors());

    // 2. Dynamically resolve additional matched Dolphin SDK symbols from re_data/vj_sdk_matches.json (or vj_text_symbols.json)
    size_t dynamic_count = 0u;
    const std::string sdk_json = find_re_data_file("vj_sdk_matches.json");
    if (!sdk_json.empty()) {
        dynamic_count = hle_.register_from_sdk_matches_json(interp_, sdk_json);
    } else {
        const std::string sym_json = find_re_data_file("vj_text_symbols.json");
        if (!sym_json.empty()) {
            dynamic_count = hle_.register_from_sdk_matches_json(interp_, sym_json);
        }
    }

    ngc::global_logger().logf(
        ngc::LogLevel::Info,
        "HLE",
        "Registered %zu anchor + %zu dynamic Dolphin SDK hooks (total active=%zu)",
        anchor_count,
        dynamic_count,
        interp_.hook_count());
}

bool VjRuntimeHost::ensure_gfx_initialized(std::string& out_info) {
#ifdef VJ_HAS_GFX
    if (gfx_host_ && gfx_host_->is_initialized()) {
        out_info = active_gfx_backend_name();
        return true;
    }
    if (gfx_init_attempted_) {
        out_info = "cpu_fallback";
        return false;
    }
    gfx_init_attempted_ = true;

    gfx_cfg_.aspect_ratio          = aspect_mode_;
    const uint32_t scale = (std::max)(1u, (std::min)(6u, gfx_cfg_.internal_scale_factor));
    if (headless_ || gfx_cfg_.render_width == 0u || gfx_cfg_.render_height == 0u) {
        gfx_cfg_.render_height = 480u * scale;
        if (aspect_mode_ == ngc::AspectRatioMode::Original_4_3) {
            gfx_cfg_.render_width = 640u * scale;
        } else if (aspect_mode_ == ngc::AspectRatioMode::Ultrawide_21_9) {
            gfx_cfg_.render_width = 1120u * scale;
        } else {
            gfx_cfg_.render_width = 854u * scale;
        }
    }

    gfx_host_ = std::make_unique<vj::DualBackendHost>(gfx_cfg_);
    std::string err;
    if (gfx_host_->initialize(err, headless_, headless_)) {
        audio_.set_soft_limiter_enabled(gfx_host_->active_backend() == vj::GraphicsBackend::Vulkan13);
        out_info = active_gfx_backend_name();
        ngc::global_logger().logf(ngc::LogLevel::Info, "GFX", "DualBackendHost ready (%s)", out_info.c_str());
        return true;
    }

    gfx_host_.reset();
    out_info = "cpu_fallback (" + err + ")";
    ngc::global_logger().log(ngc::LogLevel::Warn, "GFX", out_info);
    return false;
#else
    out_info = "cpu_only";
    return false;
#endif
}

#if defined(VJ_HAS_GFX) && defined(VJ_HAS_L10N)
void VjRuntimeHost::ensure_l10n_loaded() {
    if (gfx_cfg_.language == vj::GameLanguage::Japanese || !gfx_cfg_.enable_hd_chinese_font) {
        l10n_dict_loaded_ = false;
        l10n_tracker_.set_dictionary(nullptr);
        return;
    }
    std::string req_rel = gfx_cfg_.locale_overlay_path;
    if (gfx_cfg_.language == vj::GameLanguage::English) {
        req_rel = "assets/locales/en_US.json";
    } else if (req_rel.empty()) {
        req_rel = "assets/locales/zh_CN.json";
    }
    if (l10n_dict_loaded_ && loaded_locale_path_ == req_rel) {
        return;
    }

    std::error_code ec;
    fs::path resolved;
    fs::path cur = fs::current_path(ec);
    for (int depth = 0; depth < 5 && !cur.empty(); ++depth) {
        const fs::path cand = cur / req_rel;
        if (fs::is_regular_file(cand, ec)) {
            resolved = cand;
            break;
        }
        cur = cur.parent_path();
    }
    if (resolved.empty() && fs::is_regular_file(req_rel, ec)) {
        resolved = req_rel;
    }
    if (!resolved.empty() && l10n_dict_.load_from_json(resolved.string())) {
        l10n_dict_loaded_ = true;
        loaded_locale_path_ = req_rel;
        l10n_tracker_.set_dictionary(&l10n_dict_);
        ngc::global_logger().logf(
            ngc::LogLevel::Info,
            "L10N",
            "Loaded HD comic overlay dictionary '%s' (locale=%s entries=%zu)",
            resolved.string().c_str(),
            l10n_dict_.locale().c_str(),
            l10n_dict_.text_entry_count());
    } else {
        l10n_dict_loaded_ = false;
        l10n_tracker_.set_dictionary(nullptr);
    }
}

void VjRuntimeHost::append_l10n_overlays(vj::GXFrameData& gx_frame) {
    ensure_l10n_loaded();
    if (!l10n_dict_loaded_ || gfx_cfg_.language == vj::GameLanguage::Japanese || !gfx_cfg_.enable_hd_chinese_font) {
        overlay_text_count_ = static_cast<uint32_t>(gx_frame.overlay_texts.size());
        return;
    }

    active_font_lines_.erase(
        std::remove_if(active_font_lines_.begin(), active_font_lines_.end(), [&](const ObservedFontLine& line) {
            return (frame_count_ > line.last_frame) && ((frame_count_ - line.last_frame) > 150u);
        }),
        active_font_lines_.end());

    l10n_tracker_.begin_frame(frame_count_, aspect_mode_);
    // True in-place localization:
    //  1) OSGetFontTexel system strings are translated & rasterized directly into the game's
    //     own I4 glyph buffers in VjDolphinHle (zero dark-plaque overlay, zero Japanese bleed).
    //  2) In-game *mes.eff CI4 TPL text strips are replaced in-place inside decode_fn below.
    overlay_text_count_ = static_cast<uint32_t>(gx_frame.overlay_texts.size());
}
#endif

std::string VjRuntimeHost::active_gfx_backend_name() const {
#ifdef VJ_HAS_GFX
    if (gfx_host_ && gfx_host_->is_initialized()) {
        return (gfx_host_->active_backend() == vj::GraphicsBackend::Vulkan13) ? "Vulkan13" : "Direct3D11";
    }
#endif
    return "CPU_Fallback";
}

void VjRuntimeHost::present_xfb_to_gfx_backend(uint32_t src_w, uint32_t src_h, const uint8_t* rgba8, bool display_as_43, bool diagnostic) {
#ifdef VJ_HAS_GFX
    last_xfb_present_ = 0;
    if (!rgba8 || src_w == 0u || src_h == 0u) return;
    std::string gfx_info;
    if (!ensure_gfx_initialized(gfx_info) || !gfx_host_) return;
    const uint64_t field = hle_.vi_state().retrace_cnt;
    if (!diagnostic && !h4m_av_pacer_.can_present_for_vi_field(field)) return;

    gfx_host_->set_presentation_surface(display_as_43 ? vj::PresentationSurfaceKind::FixedAspectCard2D
                                                     : vj::PresentationSurfaceKind::Live3DGameplay);
    const uint64_t submitted = gfx_host_->submitted_output_frames();
    gfx_host_->begin_frame(0.04f, 0.04f, 0.06f);
    if (!gfx_host_->submit_xfb_rgba8(src_w, src_h, rgba8, display_as_43)) return;
    gfx_host_->end_frame_and_present();
    if (gfx_host_->submitted_output_frames() == submitted) return;
    if (!diagnostic) {
        last_xfb_present_ = gfx_host_->submitted_output_frames();
        h4m_av_pacer_.record_present_for_vi_field(field);
    }
#else
    (void)src_w;
    (void)src_h;
    (void)rgba8;
    (void)display_as_43;
    (void)diagnostic;
#endif
}

void VjRuntimeHost::handle_gx_copy_tex(uint32_t dest_vaddr, const GxTexCopyParams& params, bool clear) {
#ifdef VJ_HAS_GFX
    const auto copy_t0 = std::chrono::steady_clock::now();
    struct CopyTexTimerGuard {
        uint64_t& acc;
        uint32_t& cnt;
        std::chrono::steady_clock::time_point t0;
        ~CopyTexTimerGuard() {
            acc += static_cast<uint64_t>(
                std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count());
            cnt += 1u;
        }
    } copy_timer_guard{prof_copy_tex_ns_, prof_copy_tex_calls_, copy_t0};
    if (dest_vaddr < kGcRamBase || dest_vaddr - kGcRamBase >= kGcRamSize) return;

    // Derive effective destination dimensions matching Dolphin GXSetTexCopyDst/GXCopyTex semantics
    uint16_t src_w = (params.src_w > 0u) ? params.src_w : static_cast<uint16_t>(vj::kGvfj08DefaultEfbWidth);
    uint16_t src_h = (params.src_h > 0u) ? params.src_h : static_cast<uint16_t>(vj::kGvfj08DefaultEfbHeight);
    uint16_t dst_w = (params.dst_w > 0u) ? params.dst_w : static_cast<uint16_t>((std::max)(1u, static_cast<uint32_t>(src_w) >> (params.mipmap ? 1u : 0u)));
    uint16_t dst_h = (params.dst_h > 0u) ? params.dst_h : static_cast<uint16_t>((std::max)(1u, static_cast<uint32_t>(src_h) >> (params.mipmap ? 1u : 0u)));
    dst_w = static_cast<uint16_t>(std::clamp<uint32_t>(dst_w, 1u, 1024u));
    dst_h = static_cast<uint16_t>(std::clamp<uint32_t>(dst_h, 1u, 1024u));

    const uint32_t raw_fmt = params.dst_fmt;
    uint32_t tf_fmt = vj::GX_TF_RGBA8;
    switch (raw_fmt) {
        case 0x0u: case 0x20u: case 0x30u: tf_fmt = vj::GX_TF_I4; break;
        case 0x1u: case 0x11u: case 0x27u: case 0x28u: case 0x29u: case 0x2Au: case 0x39u: case 0x3Au:
            tf_fmt = vj::GX_TF_I8; break;
        case 0x2u: case 0x22u: tf_fmt = vj::GX_TF_IA4; break;
        case 0x3u: case 0x13u: case 0x23u: case 0x2Bu: case 0x2Cu: case 0x3Cu:
            tf_fmt = vj::GX_TF_IA8; break;
        case 0x4u: tf_fmt = vj::GX_TF_RGB565; break;
        case 0x5u: tf_fmt = vj::GX_TF_RGB5A3; break;
        default:   tf_fmt = vj::GX_TF_RGBA8; break;
    }

    // GXCopyDisp(clear) leaves this rectangle at the latched clear color. A
    // later copy before the first draw can materialize RGB565 directly in MEM1.
    const bool pending = gx_decoder_.has_pending_draws();
    const auto cleared = cleared_efb_rect_;
    if (pending || clear) cleared_efb_rect_ = {};
    if (!pending && tf_fmt == vj::GX_TF_RGB565 && !(dst_w % 4u) && !(dst_h % 4u) &&
        cleared[0] <= params.src_x && cleared[1] <= params.src_y &&
        params.src_x + src_w <= cleared[0] + cleared[2] && params.src_y + src_h <= cleared[1] + cleared[3]) {
        const uint16_t rgb = vj::gfx::VjGxPixelFmtTranscoder::encode_rgb565(
            static_cast<uint8_t>(cleared_efb_rgb_ >> 24), static_cast<uint8_t>(cleared_efb_rgb_ >> 16),
            static_cast<uint8_t>(cleared_efb_rgb_ >> 8));
        std::vector<uint8_t> tiled(static_cast<size_t>(dst_w) * dst_h * 2u, 0u);
        if (rgb) {
            for (size_t i = 0; i < tiled.size(); i += 2u) {
                tiled[i] = static_cast<uint8_t>(rgb >> 8);
                tiled[i + 1u] = static_cast<uint8_t>(rgb);
            }
        }
        if (mem_.write_bytes(dest_vaddr, tiled.data(), tiled.size()) && gfx_host_)
            gfx_host_->invalidate_efb_copy_texture_cache(dest_vaddr);
        return;
    }
    std::vector<uint8_t> pre_hud_rgba;
    if (perf_trace_enabled_ && (hle_.gx_copy_tex_count() <= 8u || hle_.vi_state().retrace_cnt % 300u == 0u)) {
        const auto disp = gx_decoder_.disp_copy_src();
        ngc::global_logger().logf(ngc::LogLevel::Info, "COPY_PERF",
            "pending=%u src=(%u,%u,%u,%u) dst=%ux%u fmt=%u clear=%u display=(%u,%u,%u,%u) readback_dirty=%u",
            pending ? 1u : 0u, params.src_x, params.src_y, src_w, src_h, dst_w, dst_h, raw_fmt, clear ? 1u : 0u,
            disp[0], disp[1], disp[2], disp[3],
            fb_readback_dirty_ ? 1u : 0u);
    }
    uint32_t pre_hud_w = 0u;
    uint32_t pre_hud_h = 0u;

    // Draw into the EFB and copy directly to a GPU-resident VRAM texture (zero CPU readback / zero tile encode).
    if (pending) {
        std::string gfx_info;
        if (ensure_gfx_initialized(gfx_info) && gfx_host_) {
            const auto& snap = gx_decoder_.pending_copy_frame(hle_.vi_state().copy_clear_rgba);
            const auto& disp = snap.disp_copy_src;
            const vj::TextureDecodeFn decode = [this](const vj::GXBoundTexture& tex, const vj::GXTlutSlot& tlut) {
                return decode_gx_texture(tex, tlut);
            };
            const bool full_surface = params.src_x == disp[0] && params.src_y == disp[1] &&
                src_w == disp[2] && src_h == disp[3];
            vj::GXBoundTexture target{};
            target.data_vaddr = dest_vaddr;
            target.width = dst_w;
            target.height = dst_h;
            target.format = tf_fmt;
            if (full_surface && gfx_host_->copy_efb_to_gpu_texture(target, snap, decode)) {
                if (clear) gx_decoder_.clear_frame_geometry();
                return;
            }
            // Fallback (e.g. D3D11): preserve deferred screenshot and perform CPU readback + tile encode.
            refresh_fb_readback_if_dirty();
            (void)gfx_host_->render_efb_and_capture(snap, decode, pre_hud_w, pre_hud_h, pre_hud_rgba);
        }
        if (clear) gx_decoder_.clear_frame_geometry();
    }

    const uint32_t efb_ref_w = (std::max<uint32_t>)(vj::kGvfj08DefaultEfbWidth, static_cast<uint32_t>(params.src_x) + static_cast<uint32_t>(src_w));
    const uint32_t efb_ref_h = (std::max<uint32_t>)(vj::kGvfj08DefaultEfbHeight, static_cast<uint32_t>(params.src_y) + static_cast<uint32_t>(src_h));
    const uint32_t clear_be  = hle_.vi_state().copy_clear_rgba;
    const uint8_t  clr_r     = static_cast<uint8_t>((clear_be >> 24) & 0xFFu);
    const uint8_t  clr_g     = static_cast<uint8_t>((clear_be >> 16) & 0xFFu);
    const uint8_t  clr_b     = static_cast<uint8_t>((clear_be >> 8) & 0xFFu);
    const uint8_t  clr_a     = static_cast<uint8_t>(clear_be & 0xFFu);

    const bool use_pre_hud = (!pre_hud_rgba.empty() && pre_hud_w > 0u && pre_hud_h > 0u);
    if (!use_pre_hud) {
        refresh_fb_readback_if_dirty();
    }
    const uint8_t* src_buf = use_pre_hud ? pre_hud_rgba.data() : ((!fb_rgba_.empty() && fb_width_ > 0u && fb_height_ > 0u) ? fb_rgba_.data() : nullptr);
    const uint32_t src_bw  = use_pre_hud ? pre_hud_w : fb_width_;
    const uint32_t src_bh  = use_pre_hud ? pre_hud_h : fb_height_;
    const bool have_fb     = (src_buf != nullptr && src_bw > 0u && src_bh > 0u);

    float vp_x = 0.0f;
    float vp_y = 0.0f;
    float vp_w = static_cast<float>(src_bw);
    float vp_h = static_cast<float>(src_bh);
    if (have_fb && aspect_mode_ == ngc::AspectRatioMode::Original_4_3 && src_bh > 0u) {
        const float target_w = static_cast<float>(src_bh) * (4.0f / 3.0f);
        if (target_w < static_cast<float>(src_bw)) {
            vp_x = (static_cast<float>(src_bw) - target_w) * 0.5f;
            vp_w = target_w;
        }
    }

    auto sample_px = [&](uint32_t dx, uint32_t dy, uint8_t out_rgba[4]) {
        if (!have_fb) {
            out_rgba[0] = clr_r; out_rgba[1] = clr_g; out_rgba[2] = clr_b; out_rgba[3] = clr_a;
            return;
        }
        const float u_efb = (static_cast<float>(params.src_x) +
                             ((static_cast<float>(dx) + 0.5f) / static_cast<float>(dst_w)) * static_cast<float>(src_w))
                            / static_cast<float>((std::max)(1u, efb_ref_w));
        const float v_efb = (static_cast<float>(params.src_y) +
                             ((static_cast<float>(dy) + 0.5f) / static_cast<float>(dst_h)) * static_cast<float>(src_h))
                            / static_cast<float>((std::max)(1u, efb_ref_h));
        const int32_t fx = std::clamp(static_cast<int32_t>(vp_x + std::clamp(u_efb, 0.0f, 0.9999f) * vp_w),
                                      0, static_cast<int32_t>(src_bw) - 1);
        const int32_t fy = std::clamp(static_cast<int32_t>(vp_y + std::clamp(v_efb, 0.0f, 0.9999f) * vp_h),
                                      0, static_cast<int32_t>(src_bh) - 1);
        const size_t off = (static_cast<size_t>(fy) * static_cast<size_t>(src_bw) + static_cast<size_t>(fx)) * 4u;
        out_rgba[0] = src_buf[off + 0u];
        out_rgba[1] = src_buf[off + 1u];
        out_rgba[2] = src_buf[off + 2u];
        out_rgba[3] = src_buf[off + 3u];
    };

    auto sample_intensity = [&](uint32_t dx, uint32_t dy, uint8_t& out_i, uint8_t& out_a) {
        uint8_t c[4]{};
        sample_px(dx, dy, c);
        out_a = c[3];
        if (raw_fmt == 0x28u || raw_fmt == 0x20u) out_i = c[0];
        else if (raw_fmt == 0x29u) out_i = c[1];
        else if (raw_fmt == 0x2Au) out_i = c[2];
        else if (raw_fmt == 0x27u) out_i = c[3];
        else out_i = static_cast<uint8_t>((static_cast<uint32_t>(c[0]) * 77u + static_cast<uint32_t>(c[1]) * 150u + static_cast<uint32_t>(c[2]) * 29u) >> 8);
    };

    const size_t tiled_bytes = vj::gfx::VjGxPixelFmtTranscoder::compute_tiled_byte_size(dst_w, dst_h, tf_fmt);
    if (tiled_bytes == 0u || !mem_.is_valid_range(dest_vaddr, tiled_bytes)) return;
    std::vector<uint8_t> encoded(tiled_bytes, 0u);

    if (tf_fmt == vj::GX_TF_I4) {
        const size_t bx = (static_cast<size_t>(dst_w) + 7u) / 8u;
        for (uint32_t ty = 0u, tr = 0u; ty < dst_h; ty += 8u, ++tr) {
            for (uint32_t tx = 0u, tc = 0u; tx < dst_w; tx += 8u, ++tc) {
                const size_t tb = (static_cast<size_t>(tr) * bx + static_cast<size_t>(tc)) * 32u;
                for (uint32_t py = 0u; py < 8u && ty + py < dst_h; ++py) {
                    for (uint32_t px = 0u; px < 8u && tx + px < dst_w; px += 2u) {
                        uint8_t i0 = 0u, a0 = 0u, i1 = 0u, a1 = 0u;
                        sample_intensity(tx + px, ty + py, i0, a0);
                        if (tx + px + 1u < dst_w) sample_intensity(tx + px + 1u, ty + py, i1, a1);
                        encoded[tb + static_cast<size_t>(py) * 4u + (px >> 1u)] = static_cast<uint8_t>((i0 & 0xF0u) | (i1 >> 4u));
                    }
                }
            }
        }
    } else if (tf_fmt == vj::GX_TF_I8) {
        const size_t bx = (static_cast<size_t>(dst_w) + 7u) / 8u;
        for (uint32_t ty = 0u, tr = 0u; ty < dst_h; ty += 4u, ++tr) {
            for (uint32_t tx = 0u, tc = 0u; tx < dst_w; tx += 8u, ++tc) {
                const size_t tb = (static_cast<size_t>(tr) * bx + static_cast<size_t>(tc)) * 32u;
                for (uint32_t py = 0u; py < 4u && ty + py < dst_h; ++py) {
                    for (uint32_t px = 0u; px < 8u && tx + px < dst_w; ++px) {
                        uint8_t ii = 0u, aa = 0u;
                        sample_intensity(tx + px, ty + py, ii, aa);
                        encoded[tb + static_cast<size_t>(py) * 8u + px] = ii;
                    }
                }
            }
        }
    } else if (tf_fmt == vj::GX_TF_IA4) {
        const size_t bx = (static_cast<size_t>(dst_w) + 7u) / 8u;
        for (uint32_t ty = 0u, tr = 0u; ty < dst_h; ty += 4u, ++tr) {
            for (uint32_t tx = 0u, tc = 0u; tx < dst_w; tx += 8u, ++tc) {
                const size_t tb = (static_cast<size_t>(tr) * bx + static_cast<size_t>(tc)) * 32u;
                for (uint32_t py = 0u; py < 4u && ty + py < dst_h; ++py) {
                    for (uint32_t px = 0u; px < 8u && tx + px < dst_w; ++px) {
                        uint8_t ii = 0u, aa = 0u;
                        sample_intensity(tx + px, ty + py, ii, aa);
                        encoded[tb + static_cast<size_t>(py) * 8u + px] = static_cast<uint8_t>((aa & 0xF0u) | (ii >> 4u));
                    }
                }
            }
        }
    } else if (tf_fmt == vj::GX_TF_IA8) {
        const size_t bx = (static_cast<size_t>(dst_w) + 3u) / 4u;
        for (uint32_t ty = 0u, tr = 0u; ty < dst_h; ty += 4u, ++tr) {
            for (uint32_t tx = 0u, tc = 0u; tx < dst_w; tx += 4u, ++tc) {
                const size_t tb = (static_cast<size_t>(tr) * bx + static_cast<size_t>(tc)) * 32u;
                for (uint32_t py = 0u; py < 4u && ty + py < dst_h; ++py) {
                    for (uint32_t px = 0u; px < 4u && tx + px < dst_w; ++px) {
                        uint8_t c[4]{};
                        sample_px(tx + px, ty + py, c);
                        uint8_t b0 = c[3];
                        uint8_t b1 = static_cast<uint8_t>((static_cast<uint32_t>(c[0]) * 77u + static_cast<uint32_t>(c[1]) * 150u + static_cast<uint32_t>(c[2]) * 29u) >> 8);
                        if (raw_fmt == 0x2Bu) { b0 = c[0]; b1 = c[1]; }
                        else if (raw_fmt == 0x2Cu) { b0 = c[1]; b1 = c[2]; }
                        const size_t off = tb + (static_cast<size_t>(py) * 4u + px) * 2u;
                        encoded[off + 0u] = b0;
                        encoded[off + 1u] = b1;
                    }
                }
            }
        }
    } else if (tf_fmt == vj::GX_TF_RGB565 || tf_fmt == vj::GX_TF_RGB5A3) {
        const size_t bx = (static_cast<size_t>(dst_w) + 3u) / 4u;
        for (uint32_t ty = 0u, tr = 0u; ty < dst_h; ty += 4u, ++tr) {
            for (uint32_t tx = 0u, tc = 0u; tx < dst_w; tx += 4u, ++tc) {
                const size_t tb = (static_cast<size_t>(tr) * bx + static_cast<size_t>(tc)) * 32u;
                for (uint32_t py = 0u; py < 4u && ty + py < dst_h; ++py) {
                    for (uint32_t px = 0u; px < 4u && tx + px < dst_w; ++px) {
                        uint8_t c[4]{};
                        sample_px(tx + px, ty + py, c);
                        const uint16_t be16 = (tf_fmt == vj::GX_TF_RGB565)
                            ? vj::gfx::VjGxPixelFmtTranscoder::encode_rgb565(c[0], c[1], c[2])
                            : vj::gfx::VjGxPixelFmtTranscoder::encode_rgb5a3(c[0], c[1], c[2], c[3]);
                        const size_t off = tb + (static_cast<size_t>(py) * 4u + px) * 2u;
                        encoded[off + 0u] = static_cast<uint8_t>((be16 >> 8) & 0xFFu);
                        encoded[off + 1u] = static_cast<uint8_t>(be16 & 0xFFu);
                    }
                }
            }
        }
    } else {
        const size_t bx = (static_cast<size_t>(dst_w) + 3u) / 4u;
        for (uint32_t ty = 0u, tr = 0u; ty < dst_h; ty += 4u, ++tr) {
            for (uint32_t tx = 0u, tc = 0u; tx < dst_w; tx += 4u, ++tc) {
                const size_t ar = (static_cast<size_t>(tr) * bx + static_cast<size_t>(tc)) * 64u;
                const size_t gb = ar + 32u;
                for (uint32_t py = 0u; py < 4u && ty + py < dst_h; ++py) {
                    for (uint32_t px = 0u; px < 4u && tx + px < dst_w; ++px) {
                        uint8_t c[4]{};
                        sample_px(tx + px, ty + py, c);
                        const size_t off = (static_cast<size_t>(py) * 4u + px) * 2u;
                        encoded[ar + off + 0u] = c[3];
                        encoded[ar + off + 1u] = c[0];
                        encoded[gb + off + 0u] = c[1];
                        encoded[gb + off + 1u] = c[2];
                    }
                }
            }
        }
    }
    if (mem_.write_bytes(dest_vaddr, encoded.data(), encoded.size())) {
        if (gfx_host_) gfx_host_->invalidate_efb_copy_texture_cache(dest_vaddr);
    }
#else
    (void)dest_vaddr; (void)params; (void)clear;
#endif
}

#ifdef VJ_HAS_GFX
std::vector<uint8_t> VjRuntimeHost::decode_gx_texture(const vj::GXBoundTexture& tex, const vj::GXTlutSlot& tlut) {
#ifdef VJ_HAS_L10N
    if (l10n_dict_loaded_ && gfx_cfg_.language != vj::GameLanguage::Japanese &&
        gfx_cfg_.enable_hd_chinese_font && tex.content_hash != 0ull &&
        tex.width >= 16u && tex.height >= 8u) {
        std::vector<uint8_t> replaced_rgba;
        if (mes_tex_replacer_.has_spec(tex.content_hash) && mes_tex_replacer_.try_replace_texture(
                tex.content_hash,
                static_cast<uint32_t>(tex.width),
                static_cast<uint32_t>(tex.height),
                static_cast<uint32_t>(tex.format),
                replaced_rgba)) {
            return replaced_rgba;
        }
        char hkey[32]{};
        std::snprintf(hkey, sizeof(hkey), "0x%016llX", static_cast<unsigned long long>(tex.content_hash));
        const std::string hkey_str(hkey);
        const std::string sprite_key = "sprite:" + hkey_str;
        auto entry = l10n_dict_.lookup_entry_text(hkey_str);
        bool matched = (!entry.text.empty() && entry.text != hkey_str);
        if (!matched) {
            entry = l10n_dict_.lookup_entry_text(sprite_key);
            matched = (!entry.text.empty() && entry.text != sprite_key);
        }
        if (matched) {
            vj::VjV11LocalizedTextureSpec spec{};
            spec.content_hash    = tex.content_hash;
            spec.translated_utf8 = entry.text;
            spec.ink_outline_px  = 2u;
            spec.fill_rgba       = static_cast<uint32_t>(vj::l10n::ComicPaletteToken::DialogueWhite);
            if (mes_tex_replacer_.register_spec(spec) &&
                mes_tex_replacer_.try_replace_texture(
                    tex.content_hash,
                    static_cast<uint32_t>(tex.width),
                    static_cast<uint32_t>(tex.height),
                    static_cast<uint32_t>(tex.format),
                    replaced_rgba)) {
                return replaced_rgba;
            }
        } else if (tex.format == vj::GX_TF_C4) {
            // CI4 text strips are candidates until a dictionary entry confirms their identity.
            mes_tex_replacer_.record_unmapped_candidate(tex.content_hash, tex.width, tex.height, tex.format);
#ifdef _WIN32
            static std::string s_dump_dir;
            static bool s_dump_checked = false;
            if (!s_dump_checked) {
                s_dump_checked = true;
                char env_buf[512]{};
                if (GetEnvironmentVariableA("VJ_DUMP_CI4_DIR", env_buf, sizeof(env_buf)) > 0u) {
                    s_dump_dir = env_buf;
                }
            }
            if (!s_dump_dir.empty() && dumped_ci4_hashes_.insert(tex.content_hash).second) {
                auto rgba = decode_gc_texture_to_rgba8(mem_, tex, tlut);
                if (rgba.size() >= static_cast<size_t>(tex.width) * tex.height * 4u) {
                    char fname[128]{};
                    std::snprintf(fname, sizeof(fname), "/0x%016llX_%ux%u.bmp",
                                  static_cast<unsigned long long>(tex.content_hash),
                                  static_cast<unsigned>(tex.width), static_cast<unsigned>(tex.height));
                    const std::string out_path = s_dump_dir + fname;
                    const uint32_t w = tex.width, h = tex.height;
                    const uint32_t row_bytes = (w * 3u + 3u) & ~3u;
                    const uint32_t img_bytes = row_bytes * h;
                    uint8_t hdr[54]{};
                    hdr[0] = 'B'; hdr[1] = 'M';
                    const uint32_t fsize = 54u + img_bytes;
                    std::memcpy(hdr + 2, &fsize, 4);
                    const uint32_t off = 54u;
                    std::memcpy(hdr + 10, &off, 4);
                    const uint32_t biSize = 40u;
                    std::memcpy(hdr + 14, &biSize, 4);
                    std::memcpy(hdr + 18, &w, 4);
                    std::memcpy(hdr + 22, &h, 4);
                    hdr[26] = 1; hdr[28] = 24;
                    std::memcpy(hdr + 34, &img_bytes, 4);
                    std::ofstream ofs(out_path, std::ios::binary);
                    if (ofs) {
                        ofs.write(reinterpret_cast<const char*>(hdr), 54);
                        std::vector<uint8_t> row(row_bytes, 0u);
                        for (int y = static_cast<int>(h) - 1; y >= 0; --y) {
                            for (uint32_t x = 0u; x < w; ++x) {
                                const size_t si = (static_cast<size_t>(y) * w + x) * 4u;
                                const uint8_t a = rgba[si + 3u];
                                // Composite over dark slate background so white/colored text is clearly legible
                                row[x * 3u + 0u] = static_cast<uint8_t>((rgba[si + 2u] * a + 24u * (255u - a)) / 255u);
                                row[x * 3u + 1u] = static_cast<uint8_t>((rgba[si + 1u] * a + 24u * (255u - a)) / 255u);
                                row[x * 3u + 2u] = static_cast<uint8_t>((rgba[si + 0u] * a + 24u * (255u - a)) / 255u);
                            }
                            ofs.write(reinterpret_cast<const char*>(row.data()), static_cast<std::streamsize>(row_bytes));
                        }
                    }
                }
                return rgba;
            }
#endif
        }
    }
#endif
    return decode_gc_texture_to_rgba8(mem_, tex, tlut);
}
#endif

void VjRuntimeHost::flush_gx_frame_to_gfx_backend(const ViState& vi) {
#ifdef VJ_HAS_GFX
    const auto flush_t0 = std::chrono::steady_clock::now();
    struct FlushTimerGuard {
        uint64_t& acc;
        std::chrono::steady_clock::time_point t0;
        ~FlushTimerGuard() {
            acc += static_cast<uint64_t>(
                std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count());
        }
    } flush_timer_guard{prof_flush_ns_, flush_t0};
    if (!gx_decoder_.has_pending_draws()) return;
    std::string gfx_info;
    if (!ensure_gfx_initialized(gfx_info) || !gfx_host_) return;
    const uint64_t field = vi.retrace_cnt;
    if (!h4m_av_pacer_.can_present_for_vi_field(field)) return;
    cleared_efb_rect_ = {};
    presented_geometry_ = gx_decoder_.take_frame(vi.copy_clear_rgba, vi.disp_gamma, std::move(presented_geometry_));
    auto& gx_frame = presented_geometry_;

    const float cr = static_cast<float>(gx_frame.clear_rgba[0]) / 255.0f;
    const float cg = static_cast<float>(gx_frame.clear_rgba[1]) / 255.0f;
    const float cb = static_cast<float>(gx_frame.clear_rgba[2]) / 255.0f;
#ifdef VJ_HAS_L10N
    append_l10n_overlays(gx_frame);
#else
    overlay_text_count_ = static_cast<uint32_t>(gx_frame.overlay_texts.size());
#endif
    const vj::TextureDecodeFn decode_fn = [this](const vj::GXBoundTexture& tex, const vj::GXTlutSlot& tlut) {
        return decode_gx_texture(tex, tlut);
    };

    const uint64_t submitted = gfx_host_->submitted_output_frames();
    gfx_host_->set_presentation_surface(vj::PresentationSurfaceKind::Live3DGameplay);
    gfx_host_->begin_frame(cr, cg, cb);
    gfx_host_->render_frame(gx_frame, decode_fn);
    gfx_host_->end_frame_and_present();
    if (gfx_host_->submitted_output_frames() == submitted) return;
    h4m_av_pacer_.record_present_for_vi_field(field);

    // Defer expensive GPU->CPU full-resolution readback until screenshot/hash/copy_tex actually needs it.
    has_live_game_xfb_       = true;
    gx_presented_this_frame_ = true;
    fb_readback_dirty_       = true;
    gx_frames_presented_ += 1u;
    if (frame_count_ >= 3000u && large_tex_diag_keys_.size() < 16u) {
        for (size_t bi = 0u; bi < gx_frame.draw_batches.size() && large_tex_diag_keys_.size() < 16u; ++bi) {
            const auto& b = gx_frame.draw_batches[bi];
            if (!b.has_texture || b.texture.width < 256u || b.texture.height < 200u) continue;
            const uint64_t lkey =
                (static_cast<uint64_t>(b.texture.data_vaddr) << 32) |
                (static_cast<uint64_t>(b.texture.width) << 16) |
                (static_cast<uint64_t>(b.texture.format) << 8) |
                static_cast<uint64_t>(b.tev_mode & 0xFFu);
            if (std::find(large_tex_diag_keys_.begin(), large_tex_diag_keys_.end(), lkey) == large_tex_diag_keys_.end()) {
                large_tex_diag_keys_.push_back(lkey);
                ngc::global_logger().logf(
                    ngc::LogLevel::Info,
                    "GX_LARGE_TEX",
                    "f=%u batch[%zu] va=0x%08X %ux%u fmt=%u tev=%u blend=(%u,%u,%u) proj=%u gx_copy_tex=%u",
                    frame_count_, bi, b.texture.data_vaddr,
                    static_cast<unsigned>(b.texture.width), static_cast<unsigned>(b.texture.height),
                    b.texture.format, b.tev_mode, b.blend_type, b.blend_src, b.blend_dst,
                    b.proj_type, hle_.gx_copy_tex_count());
            }
        }
    }
    if (gx_frames_presented_ <= 5u) {
        const auto& b0 = gx_frame.draw_batches.front();
        ngc::global_logger().logf(
            ngc::LogLevel::Info,
            "GX_FRAME",
            "Presented live GX frame #%u via %s (%ux%u batches=%zu verts=%zu tris=%zu first_tex=%ux%u fmt=%u proj=%u tev=%u hash=0x%016llX)",
            gx_frames_presented_,
            active_gfx_backend_name().c_str(),
            fb_width_,
            fb_height_,
            gx_frame.draw_batches.size(),
            gx_frame.vertices.size(),
            gx_frame.indices.size() / 3u,
            static_cast<unsigned>(b0.texture.width),
            static_cast<unsigned>(b0.texture.height),
            b0.texture.format,
            b0.proj_type,
            b0.tev_mode,
            static_cast<unsigned long long>(compute_fb_fnv1a()));
    }
    if (gx_frames_presented_ == 1u || gx_frames_presented_ == 4u) {
        const size_t diag_cnt = (std::min)(static_cast<size_t>(2u), gx_frame.draw_batches.size());
        for (size_t bi = 0u; bi < diag_cnt; ++bi) {
            const auto& b = gx_frame.draw_batches[bi];
            uint32_t tex_nz = 0u;
            if (b.has_texture) {
                const auto rgba_dbg = decode_gc_texture_to_rgba8(mem_, b.texture, b.tlut);
                for (size_t k = 0u; k + 3u < rgba_dbg.size(); k += 4u) {
                    if ((rgba_dbg[k] | rgba_dbg[k + 1u] | rgba_dbg[k + 2u] | rgba_dbg[k + 3u]) != 0u) {
                        tex_nz += 1u;
                    }
                }
            }
            const auto uv_d = gx_decoder_.last_texcoord_diag();
            ngc::global_logger().logf(
                ngc::LogLevel::Info,
                "GX_BATCH_DIAG",
                "frame#%u batch[%zu] clear=(%u,%u,%u,%u) src=(%u,%u,%u,%u) proj_type=%u "
                "vp=(%.1f,%.1f,%.1f,%.1f,%.3f,%.3f) sc=(%u,%u,%u,%u) "
                "cull=%u z=(%u,%u) blend=(%u,%u,%u) tev=(m=%u s=%.2f c=%.2f,%.2f,%.2f,%.2f) "
                "tex=(has=%u va=0x%08X %ux%u fmt=%u nz_px=%u) uv_diag=(fmt=%u shft=%u man=%u bp=%u sc=%u,%u tm=%u tg=0x%X used=%u)",
                gx_frames_presented_, bi,
                static_cast<unsigned>(gx_frame.clear_rgba[0]), static_cast<unsigned>(gx_frame.clear_rgba[1]),
                static_cast<unsigned>(gx_frame.clear_rgba[2]), static_cast<unsigned>(gx_frame.clear_rgba[3]),
                static_cast<unsigned>(gx_frame.disp_copy_src[0]), static_cast<unsigned>(gx_frame.disp_copy_src[1]),
                static_cast<unsigned>(gx_frame.disp_copy_src[2]), static_cast<unsigned>(gx_frame.disp_copy_src[3]),
                b.proj_type,
                b.viewport[0], b.viewport[1], b.viewport[2], b.viewport[3], b.viewport[4], b.viewport[5],
                b.scissor[0], b.scissor[1], b.scissor[2], b.scissor[3],
                b.cull_mode, static_cast<unsigned>(b.z_enable), static_cast<unsigned>(b.z_write),
                b.blend_type, b.blend_src, b.blend_dst,
                b.tev_mode, b.tev_scale, b.tev_color[0], b.tev_color[1], b.tev_color[2], b.tev_color[3],
                static_cast<unsigned>(b.has_texture), b.texture.data_vaddr,
                static_cast<unsigned>(b.texture.width), static_cast<unsigned>(b.texture.height),
                b.texture.format, tex_nz,
                static_cast<unsigned>(uv_d.tex0_fmt), static_cast<unsigned>(uv_d.tex0_shft),
                static_cast<unsigned>(uv_d.manual_en), static_cast<unsigned>(uv_d.bp_written),
                static_cast<unsigned>(uv_d.s_scale), static_cast<unsigned>(uv_d.t_scale),
                uv_d.tex_mtx_idx, uv_d.xf_texgen0, static_cast<unsigned>(uv_d.tex_mtx_used));
            ngc::global_logger().logf(
                ngc::LogLevel::Info,
                "GX_BATCH_DIAG",
                "frame#%u batch[%zu] proj=[%.5f,%.5f,%.5f,%.5f | %.5f,%.5f,%.5f,%.5f | %.5f,%.5f,%.5f,%.5f | %.5f,%.5f,%.5f,%.5f]",
                gx_frames_presented_, bi,
                b.proj_mtx[0][0], b.proj_mtx[0][1], b.proj_mtx[0][2], b.proj_mtx[0][3],
                b.proj_mtx[1][0], b.proj_mtx[1][1], b.proj_mtx[1][2], b.proj_mtx[1][3],
                b.proj_mtx[2][0], b.proj_mtx[2][1], b.proj_mtx[2][2], b.proj_mtx[2][3],
                b.proj_mtx[3][0], b.proj_mtx[3][1], b.proj_mtx[3][2], b.proj_mtx[3][3]);
            const uint32_t v_dump = (std::min)(4u, b.index_count);
            for (uint32_t vidx = 0u; vidx < v_dump; ++vidx) {
                const uint32_t idx = gx_frame.indices[b.index_offset + vidx];
                if (idx >= gx_frame.vertices.size()) break;
                const auto& v = gx_frame.vertices[idx];
                const float cx = b.proj_mtx[0][0] * v.pos[0] + b.proj_mtx[0][1] * v.pos[1] + b.proj_mtx[0][2] * v.pos[2] + b.proj_mtx[0][3];
                const float cy = b.proj_mtx[1][0] * v.pos[0] + b.proj_mtx[1][1] * v.pos[1] + b.proj_mtx[1][2] * v.pos[2] + b.proj_mtx[1][3];
                const float cz = b.proj_mtx[2][0] * v.pos[0] + b.proj_mtx[2][1] * v.pos[1] + b.proj_mtx[2][2] * v.pos[2] + b.proj_mtx[2][3];
                const float cw = b.proj_mtx[3][0] * v.pos[0] + b.proj_mtx[3][1] * v.pos[1] + b.proj_mtx[3][2] * v.pos[2] + b.proj_mtx[3][3];
                ngc::global_logger().logf(
                    ngc::LogLevel::Info,
                    "GX_BATCH_DIAG",
                    "frame#%u batch[%zu] v[%u] pos=(%.2f,%.2f,%.2f) clip=(%.3f,%.3f,%.3f,%.3f z+w=%.3f) col=(%.2f,%.2f,%.2f,%.2f) uv=(%.3f,%.3f)",
                    gx_frames_presented_, bi, vidx,
                    v.pos[0], v.pos[1], v.pos[2],
                    cx, cy, cz, cw, cz + cw,
                    v.color0[0], v.color0[1], v.color0[2], v.color0[3],
                    v.uv0[0], v.uv0[1]);
            }
        }
    }
#else
    (void)vi;
#endif
}

bool VjRuntimeHost::mcp_boot(const std::string& iso_path, std::string& out_msg) {
    stage_cheats_ = {};
    std::string chosen = iso_path;
    if (chosen.empty()) {
        chosen = IsoStreamReader::auto_detect_iso_in_dir("");
    }
    if (chosen.empty()) {
        out_msg = "No ISO/GCM specified and none found in current working directory.";
        ngc::global_logger().log(ngc::LogLevel::Warn, "BOOT", out_msg);
        return false;
    }

    std::string err;
    if (!iso_.open(chosen, err)) {
        out_msg = "ISO open failed: " + err;
        ngc::global_logger().log(ngc::LogLevel::Error, "BOOT", out_msg);
        return false;
    }

    mem_.reset();
    audio_phase_thirds_us_ = 0u;
    audio_.reset();
#ifdef VJ_HAS_GFX
    if (gfx_host_) gfx_host_->invalidate_efb_copy_texture_cache(0u);
    cleared_efb_rect_ = {};
    gx_decoder_.reset();
    gx_frames_presented_     = 0u;
    gx_presented_this_frame_ = false;
#endif
    if (!iso_.load_main_dol_into_memory(mem_, dol_info_, err)) {
        dol_loaded_ = false;
        out_msg = "DOL load failed: " + err;
        ngc::global_logger().log(ngc::LogLevel::Error, "BOOT", out_msg);
        return false;
    }

    dol_loaded_ = true;
    has_live_game_xfb_ = false;
    frame_count_ = 0;
    h4m_av_pacer_.reset();
#ifdef VJ_HAS_L10N
    active_font_lines_.clear();
    dialogue_paginator_.reset();
#endif
    last_frame_was_h4m_43_ = false;
    DiscFingerprint fp{};
    fp.game_id        = iso_.game_id();
    fp.revision       = iso_.revision();
    fp.bi2_region     = iso_.region_code();
    fp.text_size      = (dol_info_.text_hi > dol_info_.text_lo) ? (dol_info_.text_hi - dol_info_.text_lo) : 0u;
    fp.apploader_date = iso_.apploader_date();
    (void)apply_region_fingerprint(fp);
    adapter_.iso_and_input = iso_.build_iso_binding_config(dol_info_);
    register_sdk_hle_hooks();
    (void)apply_card1_widescreen_patch();
    ctx_.reset(dol_info_.entry_point, dol_info_.initial_sp, dol_info_.sda1_base, dol_info_.sda2_base);
    render_diagnostic_xfb();

    char buf[288];
    std::snprintf(
        buf, sizeof(buf),
        "Mounted %s rev %u (%s), DOL entry=0x%08X text=[0x%08X..0x%08X) FST=%zu HLE=%zu gfx=%s",
        iso_.game_id().c_str(),
        static_cast<unsigned>(iso_.revision()),
        iso_.region_name().c_str(),
        dol_info_.entry_point,
        dol_info_.text_lo,
        dol_info_.text_hi,
        iso_.file_count(),
        interp_.hook_count(),
        active_gfx_backend_name().c_str());
    out_msg = buf;
    ngc::global_logger().log(ngc::LogLevel::Info, "BOOT", out_msg);
    return true;
}

bool VjRuntimeHost::mcp_reset(std::string& out_msg) {
    stage_cheats_ = {};
    frame_count_ = 0;
    has_live_game_xfb_ = false;
    h4m_av_pacer_.reset();
    ngc::global_logger().set_current_frame(0u);
    audio_phase_thirds_us_ = 0u;
    audio_.reset();
#ifdef VJ_HAS_GFX
    if (gfx_host_) gfx_host_->invalidate_efb_copy_texture_cache(0u);
    cleared_efb_rect_ = {};
    gx_decoder_.reset();
    gx_frames_presented_     = 0u;
    gx_presented_this_frame_ = false;
#endif
    if (iso_.is_open()) {
        mem_.reset();
        std::string err;
        if (!iso_.load_main_dol_into_memory(mem_, dol_info_, err)) {
            dol_loaded_ = false;
            out_msg = "Reset failed while reloading DOL: " + err;
            return false;
        }
        dol_loaded_ = true;
        register_sdk_hle_hooks();
        (void)apply_card1_widescreen_patch();
        ctx_.reset(dol_info_.entry_point, dol_info_.initial_sp, dol_info_.sda1_base, dol_info_.sda2_base);
        render_diagnostic_xfb();
        out_msg = "Runtime reset and main.dol reloaded.";
        ngc::global_logger().log(ngc::LogLevel::Info, "RUNTIME", out_msg);
        return true;
    }
    mem_.reset();
    interp_.clear_hooks();
    ctx_.reset(0u);
    dol_loaded_ = false;
    render_diagnostic_xfb();
    out_msg = "Runtime reset (no ISO mounted).";
    return true;
}

uint32_t VjRuntimeHost::mcp_step_frames(uint32_t count, uint32_t max_insns_per_frame, std::string& out_summary) {
    return step_frames(count, max_insns_per_frame, &out_summary);
}

uint32_t VjRuntimeHost::step_frames(uint32_t count, uint32_t max_insns_per_frame, std::string* summary) {
    const bool desktop = summary == nullptr;
    uint32_t stepped = 0;
    uint64_t total_exec = 0;
    StepResult last_res{};
    std::array<int16_t, kAxSubframeSamples48k * 2u> audio_pcm{};

    for (uint32_t i = 0; i < count; ++i) {
        frame_count_ = desktop ? hle_.vi_state().retrace_cnt + 1u : frame_count_ + 1u;
        ngc::global_logger().set_current_frame(frame_count_);

        const auto previous_field = hle_.vi_state().retrace_cnt;
        if (dol_loaded_ && ctx_.pc != 0u) {
            const auto t_run0 = std::chrono::steady_clock::now();
            last_res = interp_.run_budget(ctx_, mem_, max_insns_per_frame);
            total_exec += last_res.executed;
            hle_.flush_pending_callbacks(interp_, ctx_, mem_);
            prof_run_total_ns_ += static_cast<uint64_t>(
                std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t_run0).count());
        }

        const auto t_aud0 = std::chrono::steady_clock::now();
        const uint32_t fields = hle_.vi_state().retrace_cnt - previous_field;
        // The guest decoder and its DMA callbacks share one emulated clock. WinMM
        // depth controls when we run the guest, never how many guest samples we consume.
        audio_phase_thirds_us_ += uint64_t(fields) * (region_profile_.vi_timing.standard == VideoStandard::Pal50 ? 60000u : 50050u);
        while (audio_phase_thirds_us_ >= 15000u) {
            audio_phase_thirds_us_ -= 15000u;
            if (dol_loaded_ && ctx_.pc != 0u && (ctx_.msr & 0x8000u) != 0u) {
                hle_.tick_ax_callback(interp_, ctx_, mem_);
            }
            hle_.service_ai_interrupt(interp_, ctx_, mem_, false);
            audio_.mix_subframe_48khz(mem_, audio_pcm, [this] {
                hle_.service_ai_interrupt(interp_, ctx_, mem_, true);
            });
            if (audio_trace_.is_open()) {
                const auto s = audio_.stats();
                audio_trace_ << hle_.vi_state().retrace_cnt << ',' << s.output_sample_rate_hz
                    << ',' << s.dma_writes << ',' << s.dma_latches << ',' << s.dma_stereo_frames
                    << ',' << s.active_voices << ',' << s.ring_queued_buffers << ',' << s.host_frames_submitted
                    << ',' << s.ring_underrun_count << ',' << s.ring_full_drops << ',' << s.output_starts << '\n';
                audio_trace_pcm_.write(reinterpret_cast<const char*>(audio_pcm.data()), sizeof(audio_pcm));
            }
            audio_.sync_voices_to_guest_ram(mem_);
        }
        prof_audio_ns_ += static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t_aud0).count());
        prof_frames_ += desktop ? fields : 1u;
        if (prof_frames_ >= 30u) {
            if (perf_trace_enabled_) {
                const double inv = 1.0 / (static_cast<double>(prof_frames_) * 1000000.0);
                const uint64_t sub_ns = prof_copy_tex_ns_ + prof_flush_ns_ + prof_fifo_ns_ + prof_tex_bind_ns_;
                const uint64_t guest_and_hle_ns = (prof_run_total_ns_ > sub_ns)
                    ? (prof_run_total_ns_ - sub_ns) : 0ull;
                ngc::global_logger().logf(
                    ngc::LogLevel::Info, "PERF",
                    "avg30ms: vi=%u presented=%llu total=%.2f ppc=%.2f tex_bind=%.2f(%u/f) copy_tex=%.2f(%u/f) flush_vk=%.2f fifo=%.2f audio=%.2f",
                    hle_.vi_state().retrace_cnt,
#ifdef VJ_HAS_GFX
                    static_cast<unsigned long long>(gfx_host_ ? gfx_host_->completed_output_frames() : 0),
#else
                    0ull,
#endif
                    static_cast<double>(prof_run_total_ns_ + prof_audio_ns_) * inv,
                    static_cast<double>(guest_and_hle_ns) * inv,
                    static_cast<double>(prof_tex_bind_ns_) * inv,
                    prof_tex_bind_calls_ / prof_frames_,
                    static_cast<double>(prof_copy_tex_ns_) * inv,
                    prof_copy_tex_calls_ / prof_frames_,
                    static_cast<double>(prof_flush_ns_) * inv,
                    static_cast<double>(prof_fifo_ns_) * inv,
                    static_cast<double>(prof_audio_ns_) * inv);
            }
            prof_run_total_ns_ = 0ull;
            prof_copy_tex_ns_ = 0ull;
            prof_flush_ns_ = 0ull;
            prof_fifo_ns_ = 0ull;
            prof_audio_ns_ = 0ull;
            prof_tex_bind_ns_ = 0ull;
            prof_tex_bind_calls_ = 0u;
            prof_copy_tex_calls_ = 0u;
            prof_frames_ = 0u;
        }

        if ((!desktop || fields) && live_wiring_hub_ != nullptr && live_wiring_hub_->is_booted()) {
            (void)live_wiring_hub_->step_unified_frame(static_cast<uint64_t>(frame_count_), 1000.0 / 60.0);
        }
        if (!has_live_game_xfb_ && (!desktop || fields)) {
            render_diagnostic_xfb();
        }
#ifdef VJ_HAS_GFX
        if (!desktop && !headless_ && gfx_host_ && gfx_host_->is_initialized()) {
            (void)gfx_host_->pump_messages();
        }
#endif
        stepped += 1u;
    }

    if (desktop) return stepped;
    const HleStats hs = hle_.stats();
    const AudioDiagStats as = audio_.stats();
    const std::string hle_trace = hle_.recent_call_trace(12u);
#ifdef VJ_HAS_GFX
    const GxFifoStats gs = gx_decoder_.stats();
    const uint32_t gx_frames = gx_frames_presented_;
#else
    const GxFifoStats gs{};
    const uint32_t gx_frames = 0u;
#endif
    char buf[768];
    std::snprintf(
        buf, sizeof(buf),
        "stepped=%u frame=%u exec_insns=%llu status=%s pc=0x%08X last_insn=0x%08X hle_calls=%llu vi_retraces=%u dvd_reads=%u gx_frames=%u gx_draws=%llu gx_tris=%llu ax_subframes=%llu ax_nonzero=%llu gfx=%s recent_hle=[%s]",
        stepped,
        frame_count_,
        static_cast<unsigned long long>(total_exec),
        step_status_name(last_res.status),
        ctx_.pc,
        last_res.last_insn,
        static_cast<unsigned long long>(hs.total_calls),
        hs.vi_retraces,
        hs.dvd_reads,
        gx_frames,
        static_cast<unsigned long long>(gs.total_draw_calls),
        static_cast<unsigned long long>(gs.total_triangles),
        static_cast<unsigned long long>(as.subframes_mixed),
        static_cast<unsigned long long>(as.nonzero_samples),
        active_gfx_backend_name().c_str(),
        hle_trace.c_str());
    *summary = buf;
    ngc::global_logger().log(ngc::LogLevel::Debug, "STEP", *summary);
    return stepped;
}

bool VjRuntimeHost::mcp_inject_pad(const vj::mcp::PadInjectState& pad, std::string& out_msg) {
    if (pad.port >= 4u) {
        out_msg = "Invalid controller port (must be 0..3).";
        return false;
    }
    pads_[pad.port] = pad;
    if (live_wiring_hub_ != nullptr) {
        (void)live_wiring_hub_->inject_virtual_pad(
            static_cast<uint8_t>(pad.port), pad.buttons, pad.stick_x, pad.stick_y);
    }
    if (!has_live_game_xfb_) {
        render_diagnostic_xfb();
    }
    char buf[128];
    std::snprintf(
        buf, sizeof(buf),
        "Injected PAD port=%u buttons=0x%04X stick=(%d,%d)",
        pad.port,
        static_cast<unsigned>(pad.buttons),
        static_cast<int>(pad.stick_x),
        static_cast<int>(pad.stick_y));
    out_msg = buf;
    return true;
}

uint64_t VjRuntimeHost::compute_fb_fnv1a() const noexcept {
    uint64_t hash = 14695981039346656037ull;
    for (uint8_t b : fb_rgba_) {
        hash ^= static_cast<uint64_t>(b);
        hash *= 1099511628211ull;
    }
    return hash;
}

void VjRuntimeHost::render_diagnostic_xfb(bool present_to_gfx) {
    std::vector<uint8_t> diag(static_cast<size_t>(kDefaultFbWidth) * kDefaultFbHeight * 4u, 0u);
    const uint32_t bar_w = (frame_count_ * 12u) % (kDefaultFbWidth - 64u);
    const bool p0_active = (pads_[0].buttons != 0u);

    for (uint32_t y = 0; y < kDefaultFbHeight; ++y) {
        uint8_t* row = diag.data() + static_cast<size_t>(y) * kDefaultFbWidth * 4u;
        for (uint32_t x = 0; x < kDefaultFbWidth; ++x) {
            uint8_t r = 18u;
            uint8_t g = 18u;
            uint8_t b = 26u;

            if (x < 8u || x >= (kDefaultFbWidth - 8u) || y < 8u || y >= (kDefaultFbHeight - 8u)) {
                r = 214u; g = 28u; b = 28u;
            } else if (x < 12u || x >= (kDefaultFbWidth - 12u) || y < 12u || y >= (kDefaultFbHeight - 12u)) {
                r = 10u; g = 10u; b = 10u;
            } else if (y >= 24u && y < 68u && x >= 24u && x < (kDefaultFbWidth - 24u)) {
                if (dol_loaded_) {
                    r = 245u; g = 198u; b = 36u;
                } else {
                    r = 68u; g = 74u; b = 90u;
                }
            } else if (y >= 420u && y < 444u && x >= 32u && x < (32u + bar_w)) {
                r = 235u; g = 52u; b = 46u;
            } else if (p0_active && y >= 370u && y < 402u && x >= 32u && x < 160u) {
                r = 50u; g = 210u; b = 110u;
            } else if (((x ^ y) & 15u) == 0u) {
                r = 28u; g = 28u; b = 38u;
            }

            row[x * 4u + 0u] = r;
            row[x * 4u + 1u] = g;
            row[x * 4u + 2u] = b;
            row[x * 4u + 3u] = 255u;
        }
    }

    fb_width_  = kDefaultFbWidth;
    fb_height_ = kDefaultFbHeight;
    fb_rgba_   = std::move(diag);
    fb_readback_dirty_ = false;
    if (present_to_gfx) {
        present_xfb_to_gfx_backend(kDefaultFbWidth, kDefaultFbHeight, fb_rgba_.data(), true, true);
    }
}

void VjRuntimeHost::refresh_fb_readback_if_dirty() const {
#ifdef VJ_HAS_GFX
    if (!fb_readback_dirty_ || !gfx_host_ || !gfx_host_->is_initialized()) {
        return;
    }
    uint32_t cap_w = 0u;
    uint32_t cap_h = 0u;
    std::vector<uint8_t> cap_rgba;
    if (gfx_host_->capture_framebuffer_rgba8(cap_w, cap_h, cap_rgba) && !cap_rgba.empty()) {
        fb_width_  = cap_w;
        fb_height_ = cap_h;
        fb_rgba_   = std::move(cap_rgba);
    }
    fb_readback_dirty_ = false;
#endif
}

vj::mcp::FramebufferInfo VjRuntimeHost::mcp_framebuffer_info() const {
    refresh_fb_readback_if_dirty();
    vj::mcp::FramebufferInfo info{};
    info.width       = fb_width_;
    info.height      = fb_height_;
    info.format      = "RGBA8";
    info.frame_count = frame_count_;
    info.hash_fnv1a  = compute_fb_fnv1a();
    info.has_pixels  = !fb_rgba_.empty();
    return info;
}

bool VjRuntimeHost::mcp_save_screenshot_bmp(
    const std::string& out_path,
    vj::mcp::FramebufferInfo& out_info,
    std::string& out_err) const {
    out_info = mcp_framebuffer_info();
    if (out_path.empty()) {
        out_err = "Screenshot path is empty.";
        return false;
    }
    if (fb_width_ == 0u || fb_height_ == 0u || fb_rgba_.size() < static_cast<size_t>(fb_width_) * fb_height_ * 4u) {
        out_err = "Framebuffer is empty.";
        return false;
    }

    std::error_code ec;
    const fs::path p(out_path);
    if (p.has_parent_path()) {
        fs::create_directories(p.parent_path(), ec);
    }

    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
        out_err = "Failed to open BMP output file: " + out_path;
        return false;
    }

    const uint32_t row_bytes   = ((fb_width_ * 3u + 3u) & ~3u);
    const uint32_t pixel_bytes = row_bytes * fb_height_;
    const uint32_t file_size   = 54u + pixel_bytes;

    uint8_t hdr[54]{};
    hdr[0] = 'B';
    hdr[1] = 'M';
    write_le32(&hdr[2], file_size);
    write_le32(&hdr[10], 54u);
    write_le32(&hdr[14], 40u);
    write_le32(&hdr[18], fb_width_);
    write_le32(&hdr[22], fb_height_);
    write_le16(&hdr[26], 1u);
    write_le16(&hdr[28], 24u);
    write_le32(&hdr[34], pixel_bytes);
    out.write(reinterpret_cast<const char*>(hdr), sizeof(hdr));

    std::vector<uint8_t> row_buf(row_bytes, 0u);
    for (uint32_t y = 0; y < fb_height_; ++y) {
        const uint32_t src_y = (fb_height_ - 1u) - y;
        const uint8_t* src = fb_rgba_.data() + static_cast<size_t>(src_y) * fb_width_ * 4u;
        for (uint32_t x = 0; x < fb_width_; ++x) {
            row_buf[x * 3u + 0u] = src[x * 4u + 2u]; // B
            row_buf[x * 3u + 1u] = src[x * 4u + 1u]; // G
            row_buf[x * 3u + 2u] = src[x * 4u + 0u]; // R
        }
        out.write(reinterpret_cast<const char*>(row_buf.data()), static_cast<std::streamsize>(row_bytes));
    }

    if (!out.good()) {
        out_err = "I/O error while writing BMP file: " + out_path;
        return false;
    }
    return true;
}

bool VjRuntimeHost::mcp_read_be_u32(uint32_t vaddr, uint32_t& out_val, std::string& out_err) const {
    if (!mem_.is_valid_range(vaddr, 4u)) {
        out_err = "Address out of valid GameCube memory range.";
        return false;
    }
    out_val = mem_.read_u32(vaddr);
    return true;
}

bool VjRuntimeHost::mcp_write_be_u32(uint32_t vaddr, uint32_t val, std::string& out_err) {
    if (!mem_.write_u32(vaddr, val)) {
        out_err = "Address out of valid writable GameCube memory range.";
        return false;
    }
    return true;
}

vj::mcp::RegSnapshot VjRuntimeHost::mcp_read_regs() const {
    vj::mcp::RegSnapshot snap{};
    snap.pc          = ctx_.pc;
    snap.lr          = ctx_.lr;
    snap.ctr         = ctx_.ctr;
    snap.xer         = ctx_.xer;
    snap.msr         = ctx_.msr;
    snap.cr          = ctx_.pack_cr();
    std::memcpy(snap.r, ctx_.r, sizeof(snap.r));
    snap.tb_ticks    = ctx_.tb_ticks;
    snap.insn_count  = ctx_.insn_count;
    snap.frame_count = frame_count_;
    return snap;
}

vj::mcp::GxDiagInfo VjRuntimeHost::mcp_gx_diag() const {
    const ngc::OrthoBounds ortho = ngc::compute_symmetric_ortho_bounds(aspect_mode_);
    vj::mcp::GxDiagInfo gx{};
    gx.fifo_bytes         = mem_.fifo_bytes_written();
    gx.fifo_writes        = mem_.fifo_write_count();
    gx.frame_count        = frame_count_;
    gx.aspect_mode        = static_cast<uint32_t>(aspect_mode_);
    gx.target_aspect      = ortho.aspect;
    gx.ortho_left         = ortho.left;
    gx.ortho_right        = ortho.right;
    gx.ortho_top          = ortho.top;
    gx.ortho_bottom       = ortho.bottom;
    gx.overlay_text_count = overlay_text_count_;
    gx.vi_retraces = hle_.vi_state().retrace_cnt;
    gx.live_game_frame = has_live_game_xfb_;
    gx.windowed = !headless_;
    gx.gpu_backend = active_gfx_backend_name();
#ifdef VJ_HAS_GFX
    if (gfx_host_) {
        gx.dxgi_present_status = gfx_host_->dxgi_present_status();
        gx.completed_output_frames = gfx_host_->completed_output_frames();
        const auto gpu = gfx_host_->gpu_diagnostics();
        gx.gpu_adapter = gpu.adapter_name;
        gx.gpu_hardware_accelerated = gpu.hardware_accelerated;
        gx.gpu_msaa_samples = gpu.msaa_samples;
        gx.gpu_cached_states = gpu.cached_pipeline_states;
        gx.gpu_texture_hits = gpu.texture_hits;
        gx.gpu_texture_misses = gpu.texture_misses;
        gx.gpu_texture_cache_bytes = gpu.texture_cache_bytes;
        gx.gpu_descriptor_pools = gpu.descriptor_pools;
        gx.gpu_descriptor_watermark_hits = gpu.descriptor_watermark_hits;
        gx.gpu_draw_batches = gpu.last_draw_batches;
        gx.gpu_triangles = gpu.last_triangles;
    }
#endif
    return gx;
}

vj::mcp::IsoInfo VjRuntimeHost::mcp_iso_info() const {
    vj::mcp::IsoInfo info{};
    info.loaded         = iso_.is_open();
    info.path           = iso_.source_path();
    info.game_id        = iso_.game_id();
    info.title          = iso_.game_title();
    info.revision       = iso_.revision();
    info.dol_offset     = iso_.dol_offset();
    info.entry_point    = dol_info_.entry_point;
    info.fst_file_count = static_cast<uint32_t>(iso_.file_count());
    return info;
}

std::vector<std::string> VjRuntimeHost::mcp_list_fst(const std::string& filter, size_t limit) const {
    return iso_.list_files(filter, limit);
}

vj::mcp::L10nDiagInfo VjRuntimeHost::mcp_l10n_diag() const {
    vj::mcp::L10nDiagInfo out{};
    out.frame_count        = frame_count_;
    out.overlay_text_count = overlay_text_count_;
    out.translated_font_texels = hle_.translated_font_texels();
#ifdef VJ_HAS_GFX
    out.overlay_enabled = (gfx_cfg_.language != vj::GameLanguage::Japanese) && gfx_cfg_.enable_hd_chinese_font;
    if (gfx_cfg_.language == vj::GameLanguage::Japanese) {
        out.active_locale = "ja_JP";
    } else if (gfx_cfg_.language == vj::GameLanguage::English) {
        out.active_locale = "en_US";
    } else {
        out.active_locale = "zh_CN";
    }
#endif
#ifdef VJ_HAS_L10N
    const_cast<VjRuntimeHost*>(this)->ensure_l10n_loaded();
    out.dictionary_entries = static_cast<uint32_t>(l10n_dict_.text_entry_count() + l10n_dict_.id_entry_count());
    for (const auto& c : mes_tex_replacer_.snapshot_unmapped_candidates()) {
        out.unmapped_candidates.push_back({c.content_hash, c.width, c.height, c.gx_format, c.seen_count});
    }
#endif
    return out;
}

vj::mcp::AudioDiagInfo VjRuntimeHost::mcp_audio_diag() const {
    vj::mcp::AudioDiagInfo out{};
    const auto st = audio_.stats();
    out.sample_rate_hz = st.output_sample_rate_hz;
    out.active_voices  = st.active_voices;
    out.mixed_frames   = st.subframes_mixed;
    out.nonzero_samples = st.nonzero_samples;
    out.clipped_samples = st.clipped_samples;
    out.soft_limited_samples = st.soft_limited_samples;
    out.non_finite_samples = st.non_finite_samples;
    out.peak_abs = st.peak_abs;
    out.soft_limiter_active = st.soft_limiter_active;
#ifdef VJ_HAS_GFX
    out.muted         = gfx_cfg_.audio_muted;
    out.master_volume = gfx_cfg_.audio_volume;
#endif
    return out;
}

vj::mcp::RuntimeDiagInfo VjRuntimeHost::mcp_runtime_diag() const {
    vj::mcp::RuntimeDiagInfo info{};
    info.pc                    = ctx_.pc;
    info.frame_count           = frame_count_;
    info.insn_count            = ctx_.insn_count;
    info.arena_lo              = hle_.arena_lo();
    info.arena_hi              = hle_.arena_hi();
    info.free_arena_bytes      = (info.arena_hi > info.arena_lo) ? (info.arena_hi - info.arena_lo) : 0u;
    info.pending_dvd_callbacks = hle_.pending_dvd_callback_count();
#ifdef VJ_HAS_GFX
    info.submitted_gx_draw_batches = gx_decoder_.stats().total_draw_calls;
#else
    info.submitted_gx_draw_batches = (mem_.fifo_write_count() > 0u) ? 1u : 0u;
#endif

    // Active guest OS threads + main PPC execution context
    if (ctx_.pc != 0u) {
        vj::mcp::OsThreadDiagEntry main_th{};
        main_th.thread_va = 0u;
        main_th.priority  = 16;
        main_th.state     = "RUNNING";
        main_th.pc        = ctx_.pc;
        main_th.stack_ptr = ctx_.r[1];
        info.threads.push_back(std::move(main_th));
    }
    for (const auto& gt : hle_.guest_threads()) {
        if (!gt.active || gt.exited) continue;
        vj::mcp::OsThreadDiagEntry entry{};
        entry.thread_va = gt.thread_va;
        entry.priority  = gt.priority;
        entry.state     = (gt.suspend_cnt > 0) ? "SUSPENDED" : ((gt.waiting_mq != 0u) ? "WAITING" : "READY");
        entry.pc        = gt.ctx.pc != 0u ? gt.ctx.pc : gt.entry_va;
        entry.stack_ptr = gt.ctx.r[1] != 0u ? gt.ctx.r[1] : gt.stack_top;
        info.threads.push_back(std::move(entry));
    }
    info.active_thread_count = static_cast<uint32_t>(info.threads.size());

    // Verified GVFJ08 g_sys+0xAB8 VFX bitmask when g_sys pointer (0x80338F90) is initialized
    uint32_t g_sys_ptr = 0u;
    if (mem_.is_valid_range(kW7AnchorGSysPtrAddr, 4u)) {
        g_sys_ptr = mem_.read_u32(kW7AnchorGSysPtrAddr);
    }
    if (g_sys_ptr >= kW7Mem1CachedBase && g_sys_ptr < (kW7Mem1CachedEnd - 0x2000u) &&
        mem_.is_valid_range(g_sys_ptr + kW7GSysOffVfxActiveBitmask, 4u)) {
        info.vfx_mode_flags = mem_.read_u32(g_sys_ptr + kW7GSysOffVfxActiveBitmask);
        info.vfx_slow_active       = (info.vfx_mode_flags & kW7VfxSlow) != 0u;
        info.vfx_mach_speed_active = (info.vfx_mode_flags & kW7VfxMach) != 0u;
        info.vfx_zoom_active       = (info.vfx_mode_flags & kW7VfxZoom) != 0u;
    }
    return info;
}

bool VjRuntimeHost::run_self_smoke_test(const std::string& optional_iso_path, std::string& out_report) {
    std::ostringstream oss;

    // 1. Big-endian MEM1 + GX FIFO test
    mem_.reset();
    if (!mem_.write_u32(0x80004000u, 0x12345678u) ||
        mem_.read_u32(0x80004000u) != 0x12345678u ||
        mem_.read_u8(0x80004000u) != 0x12u ||
        mem_.read_u16(0x80004002u) != 0x5678u) {
        out_report = "FAIL: big-endian Memory read/write mismatch";
        return false;
    }
    mem_.write_u32(kGcFifoAddr, 0xDEADBEEFu);
    if (mem_.fifo_bytes_written() != 4u || mem_.fifo_write_count() != 1u) {
        out_report = "FAIL: GX FIFO counter mismatch";
        return false;
    }

    // 2. Synthetic PowerPC program test (integer + mtfsf 0xFDFE058E + ps_add + psq_st/psq_l + dcbz_l + blr)
    const uint32_t prog_pc = 0x80005000u;
    mem_.write_u32(prog_pc + 0u,  0x3C601234u); // lis  r3, 0x1234
    mem_.write_u32(prog_pc + 4u,  0x60635600u); // ori  r3, r3, 0x5600
    mem_.write_u32(prog_pc + 8u,  0x38830078u); // addi r4, r3, 0x0078
    mem_.write_u32(prog_pc + 12u, 0x90850000u); // stw  r4, 0(r5)
    mem_.write_u32(prog_pc + 16u, 0xFDFE058Eu); // mtfsf 0xFF, f0 (exact __OSFPRInit opcode!)
    mem_.write_u32(prog_pc + 20u, 0x1061102Au); // ps_add f3, f1, f2
    mem_.write_u32(prog_pc + 24u, 0xF0650010u); // psq_st f3, 16(r5), 0, 0
    mem_.write_u32(prog_pc + 28u, 0xE0850010u); // psq_l  f4, 16(r5), 0, 0
    mem_.write_u32(prog_pc + 32u, 0x10061FECu); // dcbz_l r6, r3 (exact __LCEnable opcode!)
    mem_.write_u32(prog_pc + 36u, 0x4E800020u); // blr

    ctx_.reset(prog_pc);
    ctx_.r[5] = 0x80006000u;
    ctx_.r[6] = 0xE0000000u - 0x12345600u; // r6 + r3 = 0xE0000000 (Locked Cache base)
    mem_.write_u32(0xE0000000u, 0xAAAAAAAAu);
    const uint64_t fpscr_bits = 0x00000004ull;
    std::memcpy(&ctx_.f[0], &fpscr_bits, sizeof(double));
    ctx_.ps0[1] = 1.5f; ctx_.ps1[1] = 2.25f;
    ctx_.ps0[2] = 0.5f; ctx_.ps1[2] = 0.75f;
    const StepResult sr = interp_.run_budget(ctx_, mem_, 32u);
    if (sr.status != StepStatus::HaltedReturnToZero ||
        ctx_.r[4] != 0x12345678u ||
        mem_.read_u32(0x80006000u) != 0x12345678u ||
        mem_.read_u32(0xE0000000u) != 0u ||
        ctx_.fpscr != 0x00000004u ||
        ctx_.ps0[4] != 2.0f ||
        ctx_.ps1[4] != 3.0f) {
        out_report = "FAIL: PPC interpreter integer/mtfsf/paired-singles/dcbz_l execution failed";
        return false;
    }

    // 3. Audio AX 5ms subframe & immediate >= end_addr loop wrap test
    audio_phase_thirds_us_ = 0u;
    audio_.reset();
    audio_.set_headless(true);
    audio_.on_ax_init();
    // Place 4 big-endian PCM16 samples in ARAM offset 0..7
    const int16_t pcm_pattern[4] = {1000, 2000, -1000, -2000};
    for (uint32_t i = 0; i < 4u; ++i) {
        const uint16_t be = bswap16(static_cast<uint16_t>(pcm_pattern[i]));
        std::memcpy(mem_.raw_aram() + i * 2u, &be, 2u);
    }
    const uint32_t vpb_va  = audio_.acquire_voice(16u, 0x80007200u);
    const uint32_t addr_va = 0x80007300u;
    mem_.write_u16(addr_va + 0u, 1u);       // loopFlag = 1
    mem_.write_u16(addr_va + 2u, 0x000Au);  // format = PCM16
    mem_.write_u16(addr_va + 4u, 0u); mem_.write_u16(addr_va + 6u, 0u);  // loop = 0
    mem_.write_u16(addr_va + 8u, 0u); mem_.write_u16(addr_va + 10u, 4u); // end  = 4
    mem_.write_u16(addr_va + 12u, 0u); mem_.write_u16(addr_va + 14u, 0u);// cur  = 0
    audio_.set_voice_addr(vpb_va, mem_, addr_va);
    audio_.set_voice_state(vpb_va, 1u);
    std::array<int16_t, kAxSubframeSamples * 2u> mixed{};
    audio_.mix_subframe(mem_, mixed);
    if (audio_.stats().nonzero_samples == 0ull || mixed[0] == 0) {
        out_report = "FAIL: VjAudioAx 5ms subframe mixer produced silence";
        return false;
    }

    // 4. YUY2 -> RGBA8 XFB conversion test
    const uint32_t yuy2_va = 0x80010000u;
    // White-ish YUY2 pixel pair: Y0=235, U=128, Y1=235, V=128
    mem_.write_u8(yuy2_va + 0u, 235u);
    mem_.write_u8(yuy2_va + 1u, 128u);
    mem_.write_u8(yuy2_va + 2u, 235u);
    mem_.write_u8(yuy2_va + 3u, 128u);
    std::vector<uint8_t> yuy2_out;
    if (!convert_gc_xfb_yuy2_to_rgba8(mem_, yuy2_va, 2u, 1u, yuy2_out) ||
        yuy2_out.size() != 8u || yuy2_out[0] < 240u || yuy2_out[1] < 240u || yuy2_out[2] < 240u) {
        out_report = "FAIL: GameCube YUY2->RGBA8 conversion mismatch";
        return false;
    }

#ifdef VJ_HAS_GFX
    // 4b. Hardware GX FIFO decoder + I4 texture decode test
    cleared_efb_rect_ = {};
    gx_decoder_.reset();
    const uint32_t i4_va = 0x80012000u;
    for (uint32_t b = 0u; b < 32u; ++b) mem_.write_u8(i4_va + b, 0xF0u);
    vj::GXBoundTexture test_tex{};
    test_tex.data_vaddr = i4_va;
    test_tex.width      = 8u;
    test_tex.height     = 8u;
    test_tex.format     = vj::GX_TF_I4;
    const auto dec_i4 = decode_gc_texture_to_rgba8(mem_, test_tex, vj::GXTlutSlot{});
    if (dec_i4.size() != 256u || dec_i4[0] != 255u || dec_i4[4] != 0u) {
        out_report = "FAIL: GX_TF_I4 tiled texture decoder mismatch";
        return false;
    }
    gx_decoder_.set_bound_texture(0u, i4_va, 8u, 8u, vj::GX_TF_I4, 0u, 0u, 0u, mem_);
    // VCD_LO: POS=direct (bits 9..10=1), CLR0=direct (bits 13..14=1); VCD_HI: TEX0=direct (bits 0..1=1)
    mem_.write_u8(kGcFifoAddr, 0x08u); mem_.write_u8(kGcFifoAddr, 0x50u); mem_.write_u32(kGcFifoAddr, (1u << 9) | (1u << 13));
    mem_.write_u8(kGcFifoAddr, 0x08u); mem_.write_u8(kGcFifoAddr, 0x60u); mem_.write_u32(kGcFifoAddr, 1u);
    // VAT_A[0]: POS=XY F32 (cnt=0, fmt=4), CLR0=RGBA8888 (cnt=1, fmt=5), TEX0=ST F32 (cnt=1, fmt=4)
    const uint32_t vat0_a = (4u << 1) | (1u << 13) | (5u << 14) | (1u << 21) | (4u << 22);
    mem_.write_u8(kGcFifoAddr, 0x08u); mem_.write_u8(kGcFifoAddr, 0x70u); mem_.write_u32(kGcFifoAddr, vat0_a);
    // GX_QUADS (0x80), 4 vertices
    mem_.write_u8(kGcFifoAddr, 0x80u); mem_.write_u16(kGcFifoAddr, 4u);
    const float qpos[4][2] = {{10.0f, 10.0f}, {34.0f, 10.0f}, {34.0f, 34.0f}, {10.0f, 34.0f}};
    const float quv[4][2]  = {{0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}};
    for (int k = 0; k < 4; ++k) {
        mem_.write_f32(kGcFifoAddr, qpos[k][0]);
        mem_.write_f32(kGcFifoAddr, qpos[k][1]);
        mem_.write_u32(kGcFifoAddr, 0xFFFFFFFFu);
        mem_.write_f32(kGcFifoAddr, quv[k][0]);
        mem_.write_f32(kGcFifoAddr, quv[k][1]);
    }
    const vj::GXFrameData gx_test_frame = gx_decoder_.take_frame(0x000000FFu, 0u);
    cleared_efb_rect_ = {};
    gx_decoder_.reset();
    if (gx_test_frame.draw_batches.size() != 1u ||
        gx_test_frame.vertices.size() != 4u ||
        gx_test_frame.indices.size() != 6u ||
        !gx_test_frame.draw_batches[0].has_texture) {
        out_report = "FAIL: VjGxFifoDecoder synthetic GX_QUADS decode mismatch";
        return false;
    }
#endif

    // 5. Archive probe & LZS encode/decode round-trip test
    const char sample_payload[] = "VIEWTIFUL_JOE_REVIVAL_LZS_TEST_PAYLOAD";
    const auto encoded = ArchiveProbe::lzs_encode_literal(
        reinterpret_cast<const uint8_t*>(sample_payload),
        sizeof(sample_payload) - 1u);
    const auto decoded = ArchiveProbe::lzs_decode(encoded.data(), encoded.size());
    if (decoded.size() != (sizeof(sample_payload) - 1u) ||
        std::memcmp(decoded.data(), sample_payload, decoded.size()) != 0) {
        out_report = "FAIL: LZS round-trip decode mismatch";
        return false;
    }

    // 6. Embedded MCP JSON-RPC + DualBackendHost test
    render_diagnostic_xfb(true);
    vj::mcp::McpStdioServer mcp(*this);
    const std::string init_reply = mcp.handle_json_rpc_message(
        R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-03-26"}})");
    const std::string wr_reply = mcp.handle_json_rpc_message(
        R"({"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"write_be_u32","arguments":{"address":"0x80007000","value":"0xCAFEBABE"}}})");
    const std::string rd_reply = mcp.handle_json_rpc_message(
        R"({"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"read_be_u32","arguments":{"address":"0x80007000"}}})");
    const std::string step_reply = mcp.handle_json_rpc_message(
        R"({"jsonrpc":"2.0","id":5,"method":"tools/call","params":{"name":"step_frames","arguments":{"frames":1}}})");
    const std::string gx_reply = mcp.handle_json_rpc_message(
        R"({"jsonrpc":"2.0","id":6,"method":"tools/call","params":{"name":"gx_diag","arguments":{}}})");

    if (init_reply.find("vj-winport-mcp") == std::string::npos ||
        wr_reply.find("0xCAFEBABE") == std::string::npos ||
        rd_reply.find("0xCAFEBABE") == std::string::npos ||
        step_reply.find("frames_stepped") == std::string::npos ||
        gx_reply.find("ortho_right") == std::string::npos) {
        out_report = "FAIL: MCP JSON-RPC self-test verification failed";
        return false;
    }

    oss << "PASS: memory_be=ok ppc_gekko=ok ax_mix=ok yuy2_xfb=ok lzs=ok mcp=ok gfx=" << active_gfx_backend_name();

    // 7. Optional live ISO boot & HLE step when a local legally owned ISO is provided or present in CWD
    const std::string iso_cand = optional_iso_path.empty()
        ? IsoStreamReader::auto_detect_iso_in_dir("")
        : optional_iso_path;
    if (!iso_cand.empty()) {
        std::string boot_msg;
        if (!mcp_boot(iso_cand, boot_msg)) {
            out_report = "FAIL: ISO boot failed: " + boot_msg;
            return false;
        }
        std::string step_summary;
        mcp_step_frames(1u, 20000u, step_summary);

        std::string dat_kind = "n/a";
        const int32_t title_ent = iso_.find_entrynum("/data/title00.dat");
        if (title_ent >= 0) {
            const auto head = iso_.read_file_slice(title_ent, 0u, 4096u);
            const auto probe = ArchiveProbe::probe_buffer(head.data(), head.size());
            dat_kind = probe.format_name;
        }
        oss << " iso=" << iso_.game_id()
            << " fst=" << iso_.file_count()
            << " aot_calls=" << interp_.aot_calls()
            << " hle_hooks=" << interp_.hook_count()
            << " title00_dat=" << dat_kind
            << " step=[" << step_summary << "]";
    } else {
        oss << " iso=none_ci_mode";
    }

    out_report = oss.str();
    return true;
}

int VjRuntimeHost::run_desktop_interactive_loop(const std::string& iso_path, uint32_t max_insns_per_frame) {
    set_headless(false);
    hle_.set_skip_progscan_prompt(true);
#ifdef VJ_HAS_GFX
    hle_.set_xfb_reuse_query([this] {
        return (hle_.vi_state().retrace_cnt % 30u) != 0u && last_xfb_present_ != 0 &&
            gfx_host_ && gfx_host_->can_reuse_output(last_xfb_present_);
    });
#endif

    std::string gfx_info;
    const bool gfx_ready = ensure_gfx_initialized(gfx_info);
    if (!gfx_ready) {
        const std::string msg = "Failed to initialize Vulkan 1.3 or Direct3D 11 window: " + gfx_info;
        ngc::global_logger().log(ngc::LogLevel::Error, "DESKTOP", msg);
#ifdef _WIN32
        MessageBoxA(nullptr, msg.c_str(), "Viewtiful Joe - Graphics Init Failed", MB_OK | MB_ICONERROR);
#endif
        return 1;
    }

    std::string boot_msg;
#ifdef VJ_HAS_GFX
    if (gfx_host_) gfx_host_->enable_desktop_present();
#endif
    if (!mcp_boot(iso_path, boot_msg)) {
        const std::string msg =
            "Failed to boot GameCube ISO:\n" + boot_msg +
            "\n\nPlease place your legally dumped Viewtiful Joe .iso/.gcm in the game folder or select it in the Launcher.";
        ngc::global_logger().log(ngc::LogLevel::Error, "DESKTOP", msg);
#ifdef _WIN32
        MessageBoxA(nullptr, msg.c_str(), "Viewtiful Joe - ISO Not Found", MB_OK | MB_ICONWARNING);
#endif
        return 1;
    }

    ngc::global_logger().logf(
        ngc::LogLevel::Info,
        "DESKTOP",
        "Entering interactive desktop loop (backend=%s, max_insns=%u)",
        gfx_info.c_str(),
        max_insns_per_frame);

    // VIWaitForRetrace yields the interpreter. The budget also bounds long decodes.
    const uint32_t insn_budget = max_insns_per_frame ? max_insns_per_frame : 2000000u;
    const auto field_duration = std::chrono::microseconds(region_profile_.vi_timing.frame_duration_us);

#ifdef _WIN32
    timeBeginPeriod(1u);
#endif

#ifdef VJ_HAS_GFX
    audio_.set_desktop_clock_sync(gfx_cfg_.limit_fps_60 && gfx_cfg_.vsync);
    auto next_deadline = std::chrono::steady_clock::now();
    const auto trace_start = next_deadline;
    auto work_start = trace_start;
    std::ofstream field_trace;
    TasDtmMovie profile_input;
#ifdef _WIN32
    wchar_t input_path[32768]{};
    const auto input_length = GetEnvironmentVariableW(L"VJ_PERF_DTM", input_path, 32768);
    if (perf_trace_enabled_ && input_length && input_length < 32768) {
        auto replay = VjTasMovieDtmCodec::load_from_file(fs::path(input_path), iso_.game_id());
        if (replay.status != TasDtmStatus::Ok) {
            ngc::global_logger().log(ngc::LogLevel::Error, "DESKTOP", "Invalid profiling controller recording");
            timeEndPeriod(1u);
            return 1;
        }
        profile_input = std::move(replay.movie);
    }
    wchar_t field_trace_path[32768]{};
    const auto path_length = GetEnvironmentVariableW(L"VJ_PERF_FIELDS", field_trace_path, 32768);
    if (perf_trace_enabled_ && path_length && path_length < 32768) {
        field_trace.open(fs::path(field_trace_path));
        field_trace << "vi,wall_us,work_us,presented,gx_frames,title,vfx,fovy,queued,underruns,drops\n";
    }
#endif
    VjV15PcHotspotProfiler profile;
    uint32_t profile_first = 0, profile_last = 0;
    std::vector<uint32_t> capture_fields;
#ifdef _WIN32
    if (perf_trace_enabled_) {
        char options[4096]{};
        auto length = GetEnvironmentVariableA("VJ_PERF_PC_RANGE", options, sizeof(options));
        if (length && length < sizeof(options)) {
            std::istringstream range(options);
            char dash{};
            if ((range >> profile_first >> dash >> profile_last) && dash == '-' &&
                profile_first && profile_first <= profile_last &&
                profile.load_symbol_entries_from_json(find_re_data_file("vj_text_symbols.json"))) {
                profile.set_enabled(true);
            }
        }
        length = GetEnvironmentVariableA("VJ_PERF_CAPTURE_FIELDS", options, sizeof(options));
        if (length && length < sizeof(options)) {
            std::istringstream fields(options);
            uint32_t field;
            while (fields >> field) {
                capture_fields.push_back(field);
                if (fields.get() != ',') break;
            }
            std::sort(capture_fields.begin(), capture_fields.end());
        }
    }
#endif
    const bool rev0 = iso_.game_id() == "GVFJ08" && iso_.revision() == 0u;
    std::chrono::steady_clock::time_point next_input_poll{};
    while (gfx_host_ && gfx_host_->pump_messages()) {
        const auto now_input = std::chrono::steady_clock::now();
        if (now_input >= next_input_poll) {
            next_input_poll = now_input + std::chrono::milliseconds(7);
            KeyboardSample kb{};
#ifdef _WIN32
            static constexpr uint8_t kTrackedKeys[] = {
                vk_code::kReturn, vk_code::kShift, vk_code::kSpace,
                vk_code::kLeft, vk_code::kUp, vk_code::kRight, vk_code::kDown,
                vk_code::kA, vk_code::kD, vk_code::kE, vk_code::kI,
                vk_code::kJ, vk_code::kK, vk_code::kL, vk_code::kO,
                vk_code::kQ, vk_code::kS, vk_code::kU, vk_code::kW,
                vk_code::kLShift, vk_code::kRShift
            };
            for (const uint8_t vk : kTrackedKeys) {
                kb.set_key(vk, (GetAsyncKeyState(static_cast<int>(vk)) & 0x8000) != 0);
            }
#endif
            const XInputSample xinput = VjInputMapper::poll_cascaded_gamepad(0u, true, true);
            set_desktop_input_sample(0u, xinput, kb);
        }

        const uint32_t prev_retraces = hle_.vi_state().retrace_cnt;
        if (!profile_input.frames.empty()) {
            const auto pad = prev_retraces < profile_input.frames.size()
                ? profile_input.frames[prev_retraces] : TasDtmPadFrame{};
            pads_[0] = {0u, pad.buttons, pad.stick_x, pad.stick_y, pad.c_stick_x, pad.c_stick_y,
                        pad.trigger_l, pad.trigger_r};
        }
        VjV15PcHotspotProfiler::active = profile.is_enabled() && prev_retraces + 1u >= profile_first &&
            prev_retraces < profile_last ? &profile : nullptr;
        step_frames(1u, insn_budget, nullptr);
        VjV15PcHotspotProfiler::active = nullptr;
        const uint32_t cur_retraces = hle_.vi_state().retrace_cnt;
        if (cur_retraces != prev_retraces && profile.is_enabled() && cur_retraces >= profile_last) {
            if (!profile.write_json_file("arena-hotspots.json", 20u))
                ngc::global_logger().log(ngc::LogLevel::Error, "PERF", "Could not write PC profile");
            profile.set_enabled(false);
        }
        if (cur_retraces != prev_retraces && std::binary_search(capture_fields.begin(), capture_fields.end(), cur_retraces)) {
            vj::mcp::FramebufferInfo info{};
            std::string error;
            if (!mcp_save_screenshot_bmp(std::to_string(cur_retraces) + ".bmp", info, error))
                ngc::global_logger().log(ngc::LogLevel::Error, "PERF", error);
        }
        if (field_trace.is_open() && cur_retraces != prev_retraces) {
            const auto end = std::chrono::steady_clock::now();
            const auto us = [](auto interval) { return std::chrono::duration_cast<std::chrono::microseconds>(interval).count(); };
            const uint32_t sys = rev0 ? mem_.read_u32(kW7AnchorGSysPtrAddr) : 0u;
            const bool valid = sys >= kW7Mem1CachedBase && sys < kW7Mem1CachedEnd - 0x2000u;
            const auto audio = audio_.stats();
            field_trace << cur_retraces << ',' << us(end - trace_start) << ',' << us(end - work_start)
                << ',' << gfx_host_->completed_output_frames() << ',' << gx_frames_presented_
                << ',' << (rev0 ? mem_.read_u32(kW7AnchorGTitleCtxBssAddr) : 0u)
                << ',' << (valid ? mem_.read_u32(sys + kW7GSysOffVfxActiveBitmask) : 0u)
                << ',' << (valid ? mem_.read_f32(sys + kW7GSysOffCameraFovyDeg) : 0.f)
                << ',' << audio.ring_queued_buffers << ',' << audio.ring_underrun_count << ',' << audio.ring_full_drops << '\n';
            if (cur_retraces % 30u == 0u) field_trace.flush();
        }

        if (cur_retraces != prev_retraces && gfx_cfg_.limit_fps_60) {
            // Charge decode, render and present against the same absolute deadline.
            // Steer gently to the device clock. An emptying queue can recover immediately.
            auto period = field_duration;
            if (const auto adjustment = audio_.desktop_pacing_adjustment_us())
                period -= std::chrono::microseconds(*adjustment);
            const auto now = std::chrono::steady_clock::now();
            next_deadline = (std::max)(next_deadline + period * (cur_retraces - prev_retraces), now - field_duration);
            if (now < next_deadline) std::this_thread::sleep_until(next_deadline);
        }
        if (cur_retraces != prev_retraces) work_start = std::chrono::steady_clock::now();
    }
#endif

#ifdef _WIN32
    timeEndPeriod(1u);
#endif

    const auto st = audio_.stats();
    ngc::global_logger().logf(ngc::LogLevel::Info, "DESKTOP",
        "Window closed: VI fields=%u WinMM frames=%llu nonzero samples=%llu underruns=%llu full-ring drops=%llu",
        hle_.vi_state().retrace_cnt, static_cast<unsigned long long>(st.host_frames_submitted),
        static_cast<unsigned long long>(st.nonzero_samples), static_cast<unsigned long long>(st.ring_underrun_count),
        static_cast<unsigned long long>(st.ring_full_drops));
    return 0;
}

} // namespace vj::runtime
