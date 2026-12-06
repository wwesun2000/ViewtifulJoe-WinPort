#include "vj_dolphin_hle.hpp"

#include "vj_v15_sdk_native_math_mem.hpp"

#include "ngc_logger.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <numeric>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace vj::runtime {

namespace {

constexpr float kPi = 3.14159265358979323846f;

inline uint8_t clamp_u8(int32_t v) noexcept {
    if (v < 0) return 0u;
    if (v > 255) return 255u;
    return static_cast<uint8_t>(v);
}

inline bool is_sjis_lead(uint8_t c) noexcept {
    return (c >= 0x81u && c <= 0x9Fu) || (c >= 0xE0u && c <= 0xFCu);
}

std::string cp932_to_utf8(const std::string& sjis) {
    if (sjis.empty()) return {};
#ifdef _WIN32
    const int wlen = MultiByteToWideChar(932u, 0u, sjis.data(), static_cast<int>(sjis.size()), nullptr, 0);
    if (wlen <= 0) return sjis;
    std::wstring wbuf(static_cast<size_t>(wlen), L'\0');
    MultiByteToWideChar(932u, 0u, sjis.data(), static_cast<int>(sjis.size()), wbuf.data(), wlen);
    const int ulen = WideCharToMultiByte(CP_UTF8, 0u, wbuf.data(), wlen, nullptr, 0, nullptr, nullptr);
    if (ulen <= 0) return sjis;
    std::string out(static_cast<size_t>(ulen), '\0');
    WideCharToMultiByte(CP_UTF8, 0u, wbuf.data(), wlen, out.data(), ulen, nullptr, nullptr);
    return out;
#else
    return sjis;
#endif
}

struct GdiFontGlyphHelper {
    static constexpr int kCellW = 24;
    static constexpr int kCellH = 24;

#ifdef _WIN32
    HDC      hdc     = nullptr;
    HBITMAP  hbmp    = nullptr;
    HBITMAP  old_bmp = nullptr;
    HFONT    hfont   = nullptr;
    HFONT    hfont_cjk = nullptr;
    HFONT    old_fnt = nullptr;
    uint8_t* bits    = nullptr;

    GdiFontGlyphHelper() {
        hdc = CreateCompatibleDC(nullptr);
        if (!hdc) return;
        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth       = kCellW;
        bmi.bmiHeader.biHeight      = -kCellH; // top-down
        bmi.bmiHeader.biPlanes      = 1;
        bmi.bmiHeader.biBitCount    = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        void* raw = nullptr;
        hbmp = CreateDIBSection(hdc, &bmi, DIB_RGB_COLORS, &raw, nullptr, 0u);
        if (hbmp && raw) {
            bits    = static_cast<uint8_t*>(raw);
            old_bmp = static_cast<HBITMAP>(SelectObject(hdc, hbmp));
        }
        hfont = CreateFontW(
            -20, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
            SHIFTJIS_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, L"MS PGothic");
        hfont_cjk = CreateFontW(
            -20, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei");
        if (hfont) {
            old_fnt = static_cast<HFONT>(SelectObject(hdc, hfont));
        }
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, RGB(255, 255, 255));
    }

    ~GdiFontGlyphHelper() {
        if (hdc) {
            if (old_fnt) SelectObject(hdc, old_fnt);
            if (old_bmp) SelectObject(hdc, old_bmp);
            DeleteDC(hdc);
        }
        if (hfont_cjk) DeleteObject(hfont_cjk);
        if (hfont) DeleteObject(hfont);
        if (hbmp)  DeleteObject(hbmp);
    }

    int32_t rasterize_codepoint(uint32_t cp, uint8_t out_gray[kCellH][kCellW]) {
        std::memset(out_gray, 0, kCellW * kCellH);
        const bool is_wide = (cp >= 0x80u);
        const int32_t fallback_w = is_wide ? 22 : 11;
        if (!hdc || !bits || cp == 0u) return fallback_w;
        if (cp == ' ') return 10;
        if (cp == 0x3000u) return 20;

        wchar_t wch[2]{};
        int wlen = 0;
        if (cp <= 0xFFFFu) {
            wch[0] = static_cast<wchar_t>(cp);
            wlen = 1;
        } else {
            const uint32_t u = cp - 0x10000u;
            wch[0] = static_cast<wchar_t>(0xD800u | (u >> 10));
            wch[1] = static_cast<wchar_t>(0xDC00u | (u & 0x3FFu));
            wlen = 2;
        }
        if (hfont_cjk) {
            SelectObject(hdc, hfont_cjk);
        }
        std::memset(bits, 0, static_cast<size_t>(kCellW) * static_cast<size_t>(kCellH) * 4u);
        SIZE ext{};
        int32_t adv_w = fallback_w;
        if (GetTextExtentPoint32W(hdc, wch, wlen, &ext) && ext.cx > 0) {
            adv_w = std::clamp(static_cast<int32_t>(ext.cx), is_wide ? 16 : 6, kCellW);
        }
        TextOutW(hdc, 1, 1, wch, wlen);
        GdiFlush();
        if (hfont) {
            SelectObject(hdc, hfont);
        }
        for (int y = 0; y < kCellH; ++y) {
            const uint8_t* row = bits + static_cast<size_t>(y) * static_cast<size_t>(kCellW) * 4u;
            for (int x = 0; x < kCellW; ++x) {
                const uint32_t b = row[x * 4 + 0];
                const uint32_t g = row[x * 4 + 1];
                const uint32_t r = row[x * 4 + 2];
                out_gray[y][x] = static_cast<uint8_t>((r + g + b) / 3u);
            }
        }
        return adv_w;
    }

    int32_t rasterize_char(const char* sjis_bytes, int byte_len, uint8_t out_gray[kCellH][kCellW]) {
        std::memset(out_gray, 0, kCellW * kCellH);
        const int32_t fallback_w = (byte_len >= 2) ? 24 : 12;
        if (!hdc || !bits || byte_len <= 0) return fallback_w;

        wchar_t wch[4]{};
        const int wlen = MultiByteToWideChar(932u, 0u, sjis_bytes, byte_len, wch, 4);
        if (wlen <= 0) return fallback_w;

        std::memset(bits, 0, static_cast<size_t>(kCellW) * static_cast<size_t>(kCellH) * 4u);
        SIZE ext{};
        int32_t adv_w = fallback_w;
        if (GetTextExtentPoint32W(hdc, wch, wlen, &ext) && ext.cx > 0) {
            adv_w = std::clamp(static_cast<int32_t>(ext.cx), (byte_len >= 2) ? 16 : 6, kCellW);
        }
        if (byte_len == 1 && sjis_bytes[0] == ' ') {
            adv_w = 10;
        }
        TextOutW(hdc, 1, 2, wch, wlen);
        GdiFlush();

        for (int y = 0; y < kCellH; ++y) {
            const uint8_t* row = bits + static_cast<size_t>(y) * static_cast<size_t>(kCellW) * 4u;
            for (int x = 0; x < kCellW; ++x) {
                const uint32_t b = row[x * 4 + 0];
                const uint32_t g = row[x * 4 + 1];
                const uint32_t r = row[x * 4 + 2];
                out_gray[y][x] = static_cast<uint8_t>((r + g + b) / 3u);
            }
        }
        return adv_w;
    }
#else
    int32_t rasterize_codepoint(uint32_t cp, uint8_t out_gray[kCellH][kCellW]) {
        std::memset(out_gray, 0, kCellW * kCellH);
        const bool is_wide = (cp >= 0x80u);
        if (cp != ' ' && cp != 0x3000u) {
            for (int y = 4; y < 20; ++y) {
                for (int x = 3; x < (is_wide ? 21 : 11); ++x) {
                    if (y == 4 || y == 19 || x == 3 || x == (is_wide ? 20 : 10)) {
                        out_gray[y][x] = 255u;
                    }
                }
            }
        }
        return is_wide ? 22 : 11;
    }

    int32_t rasterize_char(const char* sjis_bytes, int byte_len, uint8_t out_gray[kCellH][kCellW]) {
        std::memset(out_gray, 0, kCellW * kCellH);
        const bool is_space = (byte_len == 1 && sjis_bytes[0] == ' ');
        if (!is_space) {
            for (int y = 4; y < 20; ++y) {
                for (int x = 3; x < (byte_len >= 2 ? 21 : 11); ++x) {
                    if (y == 4 || y == 19 || x == 3 || x == (byte_len >= 2 ? 20 : 10)) {
                        out_gray[y][x] = 255u;
                    }
                }
            }
        }
        return (byte_len >= 2) ? 24 : 12;
    }
#endif
};

GdiFontGlyphHelper& font_glyph_helper() {
    static GdiFontGlyphHelper helper;
    return helper;
}

void write_i4_glyph_to_mem(
    Memory& mem,
    uint32_t image_va,
    int32_t pos_x,
    int32_t stride_arg,
    const uint8_t gray[GdiFontGlyphHelper::kCellH][GdiFontGlyphHelper::kCellW]) {
    if (image_va == 0u || pos_x < 0) return;
    // Dolphin SDK OSGetFontTexel stride is in 4-pixel (2-byte) units: e.g. stride=6 for a 24px (3-tile) I4 cell.
    const uint32_t tile_stride = (stride_arg >= 2) ? static_cast<uint32_t>(stride_arg / 2) : 3u;
    for (int gy = 0; gy < GdiFontGlyphHelper::kCellH; ++gy) {
        const uint32_t dst_y = static_cast<uint32_t>(gy);
        const uint32_t ty    = dst_y >> 3;
        const uint32_t py    = dst_y & 7u;
        for (int gx = 0; gx < GdiFontGlyphHelper::kCellW; ++gx) {
            const uint32_t dst_x = static_cast<uint32_t>(pos_x + gx);
            const uint32_t tx    = dst_x >> 3;
            const uint32_t px    = dst_x & 7u;
            const uint32_t byte_off = (ty * tile_stride + tx) * 32u + py * 4u + (px >> 1);
            const uint32_t va = image_va + byte_off;
            if (!mem.is_valid_range(va, 1u)) continue;
            const uint8_t nib = static_cast<uint8_t>((gray[gy][gx] >> 4) & 0xFu);
            uint8_t cur = mem.read_u8(va);
            if ((px & 1u) == 0u) {
                cur = static_cast<uint8_t>((cur & 0x0Fu) | (nib << 4));
            } else {
                cur = static_cast<uint8_t>((cur & 0xF0u) | nib);
            }
            mem.write_u8(va, cur);
        }
    }
}

} // namespace

bool convert_gc_xfb_yuy2_to_rgba8(
    const Memory& mem,
    uint32_t xfb_vaddr,
    uint32_t width,
    uint32_t height,
    std::vector<uint8_t>& out_rgba8) {
    if (xfb_vaddr == 0u || width == 0u || height == 0u || width > 1280u || height > 960u) {
        return false;
    }
    const size_t xfb_bytes = static_cast<size_t>(width) * height * 2u;
    if (!mem.is_valid_range(xfb_vaddr, xfb_bytes)) {
        return false;
    }

    out_rgba8.resize(static_cast<size_t>(width) * height * 4u);
    unsigned nonzero = 0;
    unsigned nonblack = 0;

    const uint32_t phys = xfb_vaddr & 0x01FFFFFFu;
    const uint8_t* pixels = (xfb_vaddr & 0xBE000000u) == kGcRamBase ? mem.raw_ram() + phys : nullptr;
    auto convert = [&](auto read) {
        for (uint32_t y = 0; y < height; ++y) {
            const uint32_t row_va = xfb_vaddr + y * width * 2u;
            uint8_t* dst = out_rgba8.data() + static_cast<size_t>(y) * width * 4u;
            for (uint32_t x = 0; x + 1u < width; x += 2u) {
                const uint32_t pair_va = row_va + x * 2u;
                const uint8_t raw_y0 = read(pair_va);
                const uint8_t raw_u  = read(pair_va + 1);
                const uint8_t raw_y1 = read(pair_va + 2);
                const uint8_t raw_v  = read(pair_va + 3);
                nonzero |= raw_y0 | raw_u | raw_y1 | raw_v;
                const int32_t y0 = static_cast<int32_t>(raw_y0);
                const int32_t u  = static_cast<int32_t>(raw_u) - 128;
                const int32_t y1 = static_cast<int32_t>(raw_y1);
                const int32_t v  = static_cast<int32_t>(raw_v) - 128;

                const int32_t c0 = y0 - 16;
                const int32_t c1 = y1 - 16;
                const uint8_t r0 = clamp_u8((298 * c0 + 409 * v + 128) >> 8);
                const uint8_t g0 = clamp_u8((298 * c0 - 100 * u - 208 * v + 128) >> 8);
                const uint8_t b0 = clamp_u8((298 * c0 + 516 * u + 128) >> 8);

                const uint8_t r1 = clamp_u8((298 * c1 + 409 * v + 128) >> 8);
                const uint8_t g1 = clamp_u8((298 * c1 - 100 * u - 208 * v + 128) >> 8);
                const uint8_t b1 = clamp_u8((298 * c1 + 516 * u + 128) >> 8);

                nonblack |= r0 | g0 | b0 | r1 | g1 | b1;

                dst[(x + 0u) * 4u + 0u] = r0;
                dst[(x + 0u) * 4u + 1u] = g0;
                dst[(x + 0u) * 4u + 2u] = b0;
                dst[(x + 0u) * 4u + 3u] = 255u;

                dst[(x + 1u) * 4u + 0u] = r1;
                dst[(x + 1u) * 4u + 1u] = g1;
                dst[(x + 1u) * 4u + 2u] = b1;
                dst[(x + 1u) * 4u + 3u] = 255u;
            }
        }
    };
    if (pixels) {
        convert([&](uint32_t va) { return pixels[va - xfb_vaddr]; });
    } else {
        convert([&](uint32_t va) { return mem.read_u8(va); });
    }
    return nonzero != 0 && nonblack != 0;
}

VjDolphinHle::VjDolphinHle(
    const IsoStreamReader& iso,
    VjAudioAx& audio,
    const std::array<vj::mcp::PadInjectState, 4>& pads)
    : iso_(iso), audio_(audio), pads_(pads) {}

void VjDolphinHle::reset(uint32_t arena_lo, uint32_t arena_hi) {
    arena_lo_ = (arena_lo != 0u) ? ((arena_lo + 0x1Fu) & ~0x1Fu) : 0x80340000u;
    arena_hi_ = (arena_hi > arena_lo_) ? arena_hi : 0x817C0000u;
    curr_heap_ = 0;
    for (auto& h : heaps_) h = HleHeapState{};
    guest_threads_.clear();
    active_thread_va_ = fake_thread_va_;
    in_worker_slice_  = false;
    msg_queues_.clear();
    alarms_.clear();
    open_files_.clear();
    call_counts_.clear();
    recent_distinct_calls_.clear();
    std::fill(hook_id_counts_.begin(), hook_id_counts_.end(), 0ull);
    recent_hook_count_ = 0u;
    last_recent_hook_id_ = 0xFFFFu;
    logged_font_strings_.clear();
    last_font_next_va_ = 0u;
    font_texel_calls_  = 0u;
    translated_font_texels_ = 0u;
    vi_ = ViState{};
    previous_xfb_.clear();
    tex_copy_params_ = GxTexCopyParams{};
    for (auto& t : gx_bound_textures_) t = GxBoundTexture{};
    gx_tlut_objs_.clear();
    gx_tex_region_cb_va_   = 0u;
    gx_tlut_region_cb_va_  = 0u;
    gx_draw_sync_cb_va_    = 0u;
    gx_draw_done_cb_va_    = 0u;
    ai_dsp_sample_rate_    = 0u;
    gx_copy_tex_cnt_       = 0u;
    for (auto& cs : card_slots_) {
        cs = HleCardSlot{};
    }
    gx_tex_loads_          = 0ull;
    gx_tlut_loads_         = 0ull;
    ax_vpb_next_va_        = 0x817D0000u;
    ax_vpb_used_.fill(false);
    pending_dvd_callbacks_.clear();
    in_worker_slice_       = false;
    thread_preempt_req_    = false;
    blocking_msg_spins_    = 0u;
    blocking_msg_timeouts_ = 0u;
    vi_pre_retrace_cb_va_  = 0u;
    vi_post_retrace_cb_va_ = 0u;
    ax_user_cb_va_         = 0u;
    ai_irq_pending_ = false;
    ai_dma_cb_va_          = 0u;
    shared_tb_ticks_       = 0ull;
    total_calls_           = 0ull;
    dvd_reads_      = 0u;
    dvd_bytes_read_ = 0ull;
    os_reports_     = 0u;
    gx_initialized_ = false;
    os_initialized_ = false;
    movie_audio_file_ = 0;
    h4m_stats_      = H4mBridgeStats{};
    h4m_next_pts_usec_ = 0ull;
    h4m_frame_rgba_scratch_.clear();
    h4m_pcm_scratch_.clear();
    for (uint32_t p = 0u; p < 4u; ++p) {
        last_motor_cmd_[p] = PadMotorCommand::Stop;
        last_rumble_[p]    = XInputRumbleOutput{};
    }
}

void VjDolphinHle::set_live_input_sample(
    uint32_t port,
    const XInputSample& xinput,
    const KeyboardSample& keyboard
) noexcept {
    if (port >= 4u) return;
    live_xinput_[port]   = xinput;
    live_keyboard_[port] = keyboard;
}

PadMotorCommand VjDolphinHle::last_motor_command(uint32_t port) const noexcept {
    return (port < 4u) ? last_motor_cmd_[port] : PadMotorCommand::Stop;
}

XInputRumbleOutput VjDolphinHle::last_rumble_output(uint32_t port) const noexcept {
    return (port < 4u) ? last_rumble_[port] : XInputRumbleOutput{};
}

void VjDolphinHle::record_call(const std::string& name) {
    auto it = hook_name_to_id_.find(name);
    if (it == hook_name_to_id_.end()) {
        const uint16_t id = static_cast<uint16_t>(hook_id_names_.size());
        hook_name_to_id_.emplace(name, id);
        hook_id_names_.push_back(name);
        hook_id_counts_.push_back(0ull);
        record_call_fast(id);
    } else {
        record_call_fast(it->second);
    }
}

void VjDolphinHle::record_call_fast(uint16_t hook_id) {
    total_calls_ += 1ull;
    if (hook_id >= hook_id_counts_.size()) return;
    const uint64_t cnt = ++hook_id_counts_[hook_id];
    if (cnt == 1ull) {
        ngc::global_logger().logf(ngc::LogLevel::Debug, "HLE_TRACE", "First call: %s", hook_id_names_[hook_id].c_str());
    }
    if (last_recent_hook_id_ != hook_id) {
        last_recent_hook_id_ = hook_id;
        recent_hook_ring_[recent_hook_count_ & 31u] = hook_id;
        recent_hook_count_ += 1u;
    }
}

std::string VjDolphinHle::recent_call_trace(size_t max_entries) const {
    if (recent_hook_count_ == 0u) return "none";
    const size_t avail = (std::min<size_t>)(recent_hook_count_, 32u);
    const size_t take  = (std::min<size_t>)(avail, max_entries);
    const uint32_t start_idx = recent_hook_count_ - static_cast<uint32_t>(take);
    std::string out;
    for (uint32_t i = start_idx; i < recent_hook_count_; ++i) {
        if (!out.empty()) out += "->";
        const uint16_t id = recent_hook_ring_[i & 31u];
        if (id < hook_id_names_.size()) {
            out += hook_id_names_[id];
            out += "(" + std::to_string(hook_id_counts_[id]) + ")";
        }
    }
    return out;
}

void VjDolphinHle::init_sram_buffer(Memory& mem) const {
    if (!mem.is_valid_range(fake_sram_va_, 64u)) return;
    mem.zero_range(fake_sram_va_, 64u);
    // GameCube OSSram (20 bytes) + OSSramEx (44 bytes):
    // +0x10 flags: bit 2 = stereo (0x04), bit 7 = progressive (0x80)
    // +0x12 language: 0 = Japanese (NTSC-J Revival)
    mem.write_u8(fake_sram_va_ + 0x10u, 0x84u);
    mem.write_u8(fake_sram_va_ + 0x12u, 0x00u);
    uint16_t check1 = 0u;
    uint16_t check2 = 0u;
    for (uint32_t off = 0x04u; off < 0x14u; off += 2u) {
        const uint16_t w = mem.read_u16(fake_sram_va_ + off);
        check1 = static_cast<uint16_t>(check1 + w);
        check2 = static_cast<uint16_t>(check2 + static_cast<uint16_t>(w ^ 0xFFFFu));
    }
    mem.write_u16(fake_sram_va_ + 0x00u, check1);
    mem.write_u16(fake_sram_va_ + 0x02u, check2);
}

void VjDolphinHle::invoke_guest_callback(
    const PpcInterpreter& interp,
    PPCContext& ctx,
    Memory& mem,
    uint32_t cb_va,
    uint32_t arg0,
    uint32_t arg1) {
    if (cb_va == 0u || (cb_va & 3u) != 0u || !mem.is_valid_range(cb_va, 4u)) return;
    const uint32_t saved_r0    = ctx.r[0];
    const uint32_t saved_r1    = ctx.r[1];
    uint32_t saved_vol[10]{};
    std::memcpy(saved_vol, &ctx.r[3], sizeof(saved_vol));
    double saved_f[14]{};
    float  saved_ps0[14]{};
    float  saved_ps1[14]{};
    std::memcpy(saved_f, ctx.f, sizeof(saved_f));
    std::memcpy(saved_ps0, ctx.ps0, sizeof(saved_ps0));
    std::memcpy(saved_ps1, ctx.ps1, sizeof(saved_ps1));
    const uint32_t saved_fpscr = ctx.fpscr;
    const uint32_t saved_lr    = ctx.lr;
    const uint32_t saved_ctr   = ctx.ctr;
    const uint32_t saved_xer   = ctx.xer;
    const uint32_t saved_cr    = ctx.pack_cr();
    const uint32_t saved_pc    = ctx.pc;

    // Preserve PPC EABI caller stack LR slot (r1+4) with a 16-byte aligned callback frame
    if (saved_r1 >= 0x80000100u && mem.is_valid_range(saved_r1 - 16u, 16u)) {
        const uint32_t cb_sp = (saved_r1 - 16u) & ~0xFu;
        mem.write_u32(cb_sp + 0u, saved_r1);
        mem.write_u32(cb_sp + 4u, 0u);
        ctx.r[1] = cb_sp;
    }

    ctx.r[3] = arg0;
    ctx.r[4] = arg1;
    ctx.lr   = 0u;
    ctx.pc   = cb_va;
    (void)interp.run_budget(ctx, mem, 65536u);

    ctx.r[0] = saved_r0;
    ctx.r[1] = saved_r1;
    std::memcpy(&ctx.r[3], saved_vol, sizeof(saved_vol));
    std::memcpy(ctx.f, saved_f, sizeof(saved_f));
    std::memcpy(ctx.ps0, saved_ps0, sizeof(saved_ps0));
    std::memcpy(ctx.ps1, saved_ps1, sizeof(saved_ps1));
    ctx.fpscr = saved_fpscr;
    ctx.lr    = saved_lr;
    ctx.ctr   = saved_ctr;
    ctx.xer   = saved_xer;
    ctx.unpack_cr(0xFFu, saved_cr);
    ctx.pc    = saved_pc;
}

void VjDolphinHle::flush_pending_callbacks(const PpcInterpreter& interp, PPCContext& ctx, Memory& mem) {
    while (!pending_dvd_callbacks_.empty()) {
        auto batch = std::move(pending_dvd_callbacks_);
        pending_dvd_callbacks_.clear();
        for (const auto& cb : batch) {
            invoke_guest_callback(interp, ctx, mem, cb.cb_va, cb.arg0, cb.arg1);
        }
    }
}

void VjDolphinHle::tick_ax_callback(const PpcInterpreter& interp, PPCContext& ctx, Memory& mem) {
    if (ax_user_cb_va_ != 0u) {
        invoke_guest_callback(interp, ctx, mem, ax_user_cb_va_, 0u, 0u);
    }
    flush_pending_callbacks(interp, ctx, mem);
}

void VjDolphinHle::service_ai_interrupt(const PpcInterpreter& interp, PPCContext& ctx, Memory& mem, bool completed) {
    ai_irq_pending_ |= completed && ai_dma_cb_va_ != 0u;
    if (ai_irq_pending_ && (ctx.msr & 0x8000u) && ctx.pc) {
        ai_irq_pending_ = false;
        const auto interrupted_msr = ctx.msr;
        ctx.msr &= ~0x8000u;
        invoke_guest_callback(interp, ctx, mem, ai_dma_cb_va_, 0u, 0u);
        ctx.msr = interrupted_msr;
    }
}

GuestThread* VjDolphinHle::find_guest_thread(uint32_t thread_va) {
    for (auto& t : guest_threads_) {
        if (t.thread_va == thread_va) return &t;
    }
    return nullptr;
}

void VjDolphinHle::sync_thread_to_ram(const GuestThread& t, Memory& mem, uint16_t state) {
    if (t.thread_va == 0u || !mem.is_valid_range(t.thread_va, 0x318u)) {
        return;
    }
    mem.write_u16(t.thread_va + 0x2C8u, state);
    mem.write_u32(t.thread_va + 0x2D4u, static_cast<uint32_t>(t.suspend_cnt));
    mem.write_u32(t.thread_va + 0x2DCu, static_cast<uint32_t>(t.priority));
}

bool VjDolphinHle::run_worker_slices(const PpcInterpreter& interp, Memory& mem, uint32_t max_insns_per_thread) {
    if (in_worker_slice_ || guest_threads_.empty()) return false;
    in_worker_slice_ = true;
    const uint32_t saved_active_va = active_thread_va_;
    bool ran_any_overall = false;

    for (int pass = 0; pass < 4; ++pass) {
        std::vector<size_t> order(guest_threads_.size());
        std::iota(order.begin(), order.end(), 0u);
        std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
            return guest_threads_[a].priority < guest_threads_[b].priority;
        });

        bool any_ran = false;
        thread_preempt_req_ = false;
        for (const size_t idx : order) {
            if (idx >= guest_threads_.size()) continue;
            GuestThread& t = guest_threads_[idx];
            if (!t.active || t.exited || t.suspend_cnt > 0 || t.waiting_tq != 0u) continue;
            if (t.waiting_mq != 0u) {
                auto mq_it = msg_queues_.find(t.waiting_mq);
                if (mq_it == msg_queues_.end() || mq_it->second.used_count <= 0) {
                    continue;
                }
                t.waiting_mq = 0u;
            }
            any_ran = true;
            ran_any_overall = true;
            active_thread_va_ = t.thread_va;
            sync_thread_to_ram(t, mem, 1u); // OS_THREAD_STATE_RUNNING
            if (t.ctx.tb_ticks < shared_tb_ticks_) {
                t.ctx.tb_ticks = shared_tb_ticks_;
            }
            const StepResult sr = interp.run_budget(t.ctx, mem, max_insns_per_thread);
            if (t.ctx.tb_ticks > shared_tb_ticks_) {
                shared_tb_ticks_ = t.ctx.tb_ticks;
            }
            if (sr.status == StepStatus::HaltedReturnToZero ||
                sr.status == StepStatus::PanicHalted ||
                sr.status == StepStatus::InvalidPc) {
                t.exited = true;
                sync_thread_to_ram(t, mem, 8u); // OS_THREAD_STATE_MORIBUND
                ngc::global_logger().logf(
                    ngc::LogLevel::Info,
                    "HLE_THREAD",
                    "Worker thread=0x%08X entry=0x%08X exited (status=%d pc=0x%08X from_pc=0x%08X from_insn=0x%08X lr=0x%08X ctr=0x%08X r3=0x%08X insns=%u)",
                    t.thread_va, t.entry_va, static_cast<int>(sr.status), t.ctx.pc,
                    sr.last_pc, sr.last_insn, t.ctx.lr, t.ctx.ctr, t.ctx.r[3], sr.executed);
            } else if (sr.status == StepStatus::UnsupportedOpcode) {
                t.exited = true;
                sync_thread_to_ram(t, mem, 8u);
                ngc::global_logger().logf(
                    ngc::LogLevel::Warn,
                    "HLE_THREAD",
                    "Worker thread=0x%08X hit unsupported opcode=0x%08X at pc=0x%08X",
                    t.thread_va, sr.last_insn, sr.last_pc);
            } else if (!t.exited) {
                const uint16_t post_state =
                    (t.waiting_mq != 0u || t.waiting_tq != 0u) ? 4u : 2u; // WAITING vs READY
                sync_thread_to_ram(t, mem, post_state);
            }
            if (thread_preempt_req_) {
                break;
            }
        }
        if (!any_ran) break;
    }

    active_thread_va_ = saved_active_va;
    in_worker_slice_  = false;
    return ran_any_overall;
}

HleStats VjDolphinHle::stats() const noexcept {
    HleStats s{};
    s.hooks_registered = hooks_registered_;
    s.total_calls      = total_calls_;
    s.vi_retraces      = vi_.retrace_cnt;
    s.dvd_reads        = dvd_reads_;
    s.dvd_bytes_read   = dvd_bytes_read_;
    s.os_reports       = os_reports_;
    s.gx_initialized   = gx_initialized_;
    s.os_initialized   = os_initialized_;
    return s;
}

HleHeapStats VjDolphinHle::heap_stats(int32_t heap_id) const noexcept {
    HleHeapStats out{};
    const int32_t resolved = (heap_id < 0) ? curr_heap_ : heap_id;
    if (resolved < 0 || static_cast<size_t>(resolved) >= heaps_.size()) {
        return out;
    }
    const auto& h = heaps_[static_cast<size_t>(resolved)];
    out.active             = h.active;
    out.total_bytes        = (h.end >= h.start) ? (h.end - h.start) : 0u;
    out.allocated_bytes    = h.allocated_bytes;
    out.active_allocations = static_cast<uint32_t>(h.allocations.size());
    out.free_block_count   = static_cast<uint32_t>(h.free_list.size());
    uint32_t free_sum = 0u;
    for (const auto& blk : h.free_list) {
        free_sum += blk.size;
    }
    out.free_bytes        = free_sum;
    out.total_alloc_calls = h.total_alloc_calls;
    out.total_free_calls  = h.total_free_calls;
    out.coalesced_merges  = h.coalesced_merges;
    return out;
}

uint32_t VjDolphinHle::alloc_from_heap(int32_t heap_id, uint32_t size) {
    if (size > 0xFFFFFFE0u) {
        return 0u;
    }
    const uint32_t aligned = (size == 0u) ? 32u : ((size + 31u) & ~31u);
    const int32_t resolved = (heap_id < 0) ? curr_heap_ : heap_id;
    if (resolved >= 0 && static_cast<size_t>(resolved) < heaps_.size() && heaps_[static_cast<size_t>(resolved)].active) {
        auto& h = heaps_[static_cast<size_t>(resolved)];
        // Best-fit search across coalesced 32-byte aligned free list
        size_t best_idx = h.free_list.size();
        uint32_t best_size = 0xFFFFFFFFu;
        for (size_t i = 0u; i < h.free_list.size(); ++i) {
            const uint32_t blk_sz = h.free_list[i].size;
            if (blk_sz >= aligned && blk_sz < best_size) {
                best_size = blk_sz;
                best_idx = i;
                if (blk_sz == aligned) {
                    break;
                }
            }
        }
        if (best_idx == h.free_list.size()) {
            return 0u;
        }
        const uint32_t ptr = h.free_list[best_idx].addr;
        if (h.free_list[best_idx].size == aligned) {
            h.free_list.erase(h.free_list.begin() + static_cast<std::ptrdiff_t>(best_idx));
        } else {
            h.free_list[best_idx].addr += aligned;
            h.free_list[best_idx].size -= aligned;
        }
        h.allocations[ptr] = aligned;
        h.allocated_bytes += aligned;
        h.total_alloc_calls += 1ull;
        if (ptr + aligned > h.cursor) {
            h.cursor = ptr + aligned;
        }
        return ptr;
    }
    // Fallback arena bump allocation if game calls OSAllocFromHeap before explicit OSCreateHeap
    if (arena_lo_ + aligned <= arena_hi_) {
        const uint32_t ptr = arena_lo_;
        arena_lo_ += aligned;
        return ptr;
    }
    return 0u;
}

bool VjDolphinHle::free_to_heap(int32_t heap_id, uint32_t ptr) {
    if (ptr == 0u) {
        return false;
    }
    HleHeapState* target = nullptr;
    const int32_t resolved = (heap_id < 0) ? curr_heap_ : heap_id;
    if (resolved >= 0 && static_cast<size_t>(resolved) < heaps_.size() &&
        heaps_[static_cast<size_t>(resolved)].active &&
        heaps_[static_cast<size_t>(resolved)].allocations.find(ptr) != heaps_[static_cast<size_t>(resolved)].allocations.end()) {
        target = &heaps_[static_cast<size_t>(resolved)];
    } else {
        for (auto& h : heaps_) {
            if (h.active && h.allocations.find(ptr) != h.allocations.end()) {
                target = &h;
                break;
            }
        }
    }
    if (!target) {
        return false; // Ignore unknown or double-freed pointer safely
    }

    auto alloc_it = target->allocations.find(ptr);
    const uint32_t freed_size = alloc_it->second;
    target->allocations.erase(alloc_it);
    if (target->allocated_bytes >= freed_size) {
        target->allocated_bytes -= freed_size;
    } else {
        target->allocated_bytes = 0u;
    }
    target->total_free_calls += 1ull;

    // Insert into sorted free list and coalesce adjacent predecessor/successor blocks
    auto insert_it = std::lower_bound(
        target->free_list.begin(),
        target->free_list.end(),
        ptr,
        [](const HleHeapFreeBlock& blk, uint32_t addr) { return blk.addr < addr; }
    );
    const size_t idx = static_cast<size_t>(insert_it - target->free_list.begin());
    target->free_list.insert(insert_it, HleHeapFreeBlock{ptr, freed_size});

    // Coalesce with successor
    if (idx + 1u < target->free_list.size() &&
        target->free_list[idx].addr + target->free_list[idx].size == target->free_list[idx + 1u].addr) {
        target->free_list[idx].size += target->free_list[idx + 1u].size;
        target->free_list.erase(target->free_list.begin() + static_cast<std::ptrdiff_t>(idx + 1u));
        target->coalesced_merges += 1ull;
    }
    // Coalesce with predecessor
    if (idx > 0u &&
        target->free_list[idx - 1u].addr + target->free_list[idx - 1u].size == target->free_list[idx].addr) {
        target->free_list[idx - 1u].size += target->free_list[idx].size;
        target->free_list.erase(target->free_list.begin() + static_cast<std::ptrdiff_t>(idx));
        target->coalesced_merges += 1ull;
    }
    return true;
}

std::string VjDolphinHle::format_os_report(const PPCContext& ctx, const Memory& mem) {
    const std::string fmt = mem.read_cstring(ctx.r[3], 512u);
    if (fmt.empty()) return "";

    std::string out;
    out.reserve(fmt.size() + 64u);
    uint32_t arg_reg = 4u;
    auto next_u32 = [&]() -> uint32_t {
        if (arg_reg <= 10u) return ctx.r[arg_reg++];
        return 0u;
    };

    for (size_t i = 0; i < fmt.size(); ++i) {
        if (fmt[i] != '%' || i + 1u >= fmt.size()) {
            out.push_back(fmt[i]);
            continue;
        }
        ++i;
        if (fmt[i] == '%') {
            out.push_back('%');
            continue;
        }
        // Skip flags, width, precision, length modifiers
        while (i < fmt.size() && (fmt[i] == '-' || fmt[i] == '+' || fmt[i] == ' ' || fmt[i] == '#' || fmt[i] == '0')) ++i;
        while (i < fmt.size() && (fmt[i] >= '0' && fmt[i] <= '9')) ++i;
        if (i < fmt.size() && fmt[i] == '.') {
            ++i;
            while (i < fmt.size() && (fmt[i] >= '0' && fmt[i] <= '9')) ++i;
        }
        while (i < fmt.size() && (fmt[i] == 'l' || fmt[i] == 'h' || fmt[i] == 'z')) ++i;
        if (i >= fmt.size()) break;

        char num_buf[64]{};
        const char spec = fmt[i];
        if (spec == 's') {
            out += mem.read_cstring(next_u32(), 256u);
        } else if (spec == 'd' || spec == 'i') {
            std::snprintf(num_buf, sizeof(num_buf), "%d", static_cast<int32_t>(next_u32()));
            out += num_buf;
        } else if (spec == 'u') {
            std::snprintf(num_buf, sizeof(num_buf), "%u", next_u32());
            out += num_buf;
        } else if (spec == 'x') {
            std::snprintf(num_buf, sizeof(num_buf), "%x", next_u32());
            out += num_buf;
        } else if (spec == 'X' || spec == 'p') {
            std::snprintf(num_buf, sizeof(num_buf), "0x%08X", next_u32());
            out += num_buf;
        } else if (spec == 'c') {
            out.push_back(static_cast<char>(next_u32() & 0xFFu));
        } else {
            out.push_back('%');
            out.push_back(spec);
        }
    }
    return out;
}

bool VjDolphinHle::register_named_hook(PpcInterpreter& interp, const std::string& name, uint32_t vaddr) {
    if (vaddr < kGcRamBase || vaddr >= kGcRamBase + kGcRamSize || (vaddr & 3u)) return false;

    auto bind = [&](PpcInterpreter::FunctionHook fn) -> bool {
        uint16_t hook_id = 0u;
        if (auto it = hook_name_to_id_.find(name); it != hook_name_to_id_.end()) {
            hook_id = it->second;
        } else {
            hook_id = static_cast<uint16_t>(hook_id_names_.size());
            hook_name_to_id_.emplace(name, hook_id);
            hook_id_names_.push_back(name);
            hook_id_counts_.push_back(0ull);
        }
        interp.register_hook(vaddr, [this, hook_id, f = std::move(fn)](PPCContext& ctx, Memory& mem) -> bool {
            record_call_fast(hook_id);
            return f(ctx, mem);
        });
        hooks_registered_ += 1u;
        return true;
    };

    // ---- OS Subsystem ----
    if (name == "OSInit") {
        return bind([this](PPCContext& ctx, Memory& mem) {
            os_initialized_ = true;
            mem.write_u32(0x80000028u, kGcRamSize);
            mem.write_u32(0x80000030u, arena_lo_);
            mem.write_u32(0x80000034u, arena_hi_);
            mem.write_u32(0x800000F0u, kGcRamSize);
            mem.write_u32(0x800000F8u, 162000000u);
            mem.write_u32(0x800000FCu, 486000000u);
            ngc::global_logger().log(ngc::LogLevel::Info, "HLE_OS", "OSInit() completed");
            hle_return(ctx);
            return true;
        });
    }
    if (name == "OSReport") {
        return bind([this](PPCContext& ctx, Memory& mem) {
            os_reports_ += 1u;
            const std::string line = format_os_report(ctx, mem);
            if (!line.empty()) {
                ngc::global_logger().log(ngc::LogLevel::Info, "OSReport", line);
            }
            hle_return(ctx);
            return true;
        });
    }
    if (name == "OSPanic") {
        return bind([this](PPCContext& ctx, Memory& mem) {
            const std::string file = mem.read_cstring(ctx.r[3], 128u);
            const int32_t line_no  = static_cast<int32_t>(ctx.r[4]);
            const std::string msg  = mem.read_cstring(ctx.r[5], 256u);
            ngc::global_logger().logf(ngc::LogLevel::Error, "OSPanic", "%s:%d: %s", file.c_str(), line_no, msg.c_str());
            ctx.panic_halted = true;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "OSGetArenaLo") {
        return bind([this](PPCContext& ctx, Memory&) {
            ctx.r[3] = arena_lo_;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "OSGetArenaHi") {
        return bind([this](PPCContext& ctx, Memory&) {
            ctx.r[3] = arena_hi_;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "OSSetArenaLo") {
        return bind([this](PPCContext& ctx, Memory& mem) {
            arena_lo_ = (ctx.r[3] + 0x1Fu) & ~0x1Fu;
            mem.write_u32(0x80000030u, arena_lo_);
            hle_return(ctx);
            return true;
        });
    }
    if (name == "OSSetArenaHi") {
        return bind([this](PPCContext& ctx, Memory& mem) {
            arena_hi_ = ctx.r[3] & ~0x1Fu;
            mem.write_u32(0x80000034u, arena_hi_);
            hle_return(ctx);
            return true;
        });
    }
    if (name == "OSInitAlloc") {
        return bind([this](PPCContext& ctx, Memory&) {
            const uint32_t lo = (ctx.r[3] + 0x1Fu) & ~0x1Fu;
            const uint32_t hi = ctx.r[4] & ~0x1Fu;
            arena_lo_ = lo;
            if (hi > lo) arena_hi_ = hi;
            for (auto& h : heaps_) h = HleHeapState{};
            ctx.r[3] = arena_lo_;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "OSCreateHeap") {
        return bind([this](PPCContext& ctx, Memory&) {
            const uint32_t start = (ctx.r[3] + 0x1Fu) & ~0x1Fu;
            const uint32_t end   = ctx.r[4] & ~0x1Fu;
            int32_t assigned = -1;
            if (end > start) {
                for (size_t i = 0; i < heaps_.size(); ++i) {
                    if (!heaps_[i].active) {
                        heaps_[i] = HleHeapState{};
                        heaps_[i].active = true;
                        heaps_[i].start  = start;
                        heaps_[i].end    = end;
                        heaps_[i].cursor = start;
                        heaps_[i].free_list.push_back(HleHeapFreeBlock{start, end - start});
                        assigned = static_cast<int32_t>(i);
                        break;
                    }
                }
            }
            ctx.r[3] = static_cast<uint32_t>(assigned);
            hle_return(ctx);
            return true;
        });
    }
    if (name == "OSDestroyHeap") {
        return bind([this](PPCContext& ctx, Memory&) {
            const int32_t heap_id = static_cast<int32_t>(ctx.r[3]);
            if (heap_id >= 0 && static_cast<size_t>(heap_id) < heaps_.size()) {
                heaps_[static_cast<size_t>(heap_id)] = HleHeapState{};
            }
            hle_return(ctx);
            return true;
        });
    }
    if (name == "OSCheckHeap") {
        return bind([this](PPCContext& ctx, Memory&) {
            const int32_t heap_id = static_cast<int32_t>(ctx.r[3]);
            const HleHeapStats st = heap_stats(heap_id);
            ctx.r[3] = st.active ? st.free_bytes : static_cast<uint32_t>(-1);
            hle_return(ctx);
            return true;
        });
    }
    if (name == "OSSetCurrentHeap") {
        return bind([this](PPCContext& ctx, Memory&) {
            const int32_t prev = curr_heap_;
            curr_heap_ = static_cast<int32_t>(ctx.r[3]);
            ctx.r[3] = static_cast<uint32_t>(prev);
            hle_return(ctx);
            return true;
        });
    }
    if (name == "OSAllocFromHeap") {
        return bind([this](PPCContext& ctx, Memory&) {
            const int32_t heap_id = static_cast<int32_t>(ctx.r[3]);
            const uint32_t size   = ctx.r[4];
            ctx.r[3] = alloc_from_heap(heap_id, size);
            hle_return(ctx);
            return true;
        });
    }
    if (name == "OSFreeToHeap") {
        return bind([this](PPCContext& ctx, Memory&) {
            const int32_t heap_id = static_cast<int32_t>(ctx.r[3]);
            const uint32_t ptr    = ctx.r[4];
            (void)free_to_heap(heap_id, ptr);
            hle_return(ctx);
            return true;
        });
    }
    if (name == "OSInitMessageQueue") {
        return bind([this](PPCContext& ctx, Memory&) {
            HleMsgQueue q{};
            q.msg_array_va = ctx.r[4];
            q.capacity     = static_cast<int32_t>(ctx.r[5]);
            q.first_index  = 0;
            q.used_count   = 0;
            msg_queues_[ctx.r[3]] = q;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "OSSendMessage") {
        return bind([this, &interp](PPCContext& ctx, Memory& mem) {
            const uint32_t mq_va = ctx.r[3];
            const uint32_t msg   = ctx.r[4];
            const uint32_t flags = ctx.r[5];
            auto it = msg_queues_.find(mq_va);
            if (it == msg_queues_.end() || it->second.capacity <= 0) {
                ctx.r[3] = 0u;
                hle_return(ctx);
                return true;
            }
            if (it->second.used_count >= it->second.capacity) {
                if ((flags & 1u) != 0u) {
                    if (in_worker_slice_) {
                        // Leave ctx.pc at OSSendMessage entry to retry once queue drains
                        ctx.thread_yield_requested = true;
                        return true;
                    }
                    constexpr int kMaxBlockingSendSpins = 256;
                    bool drained = false;
                    for (int spin = 0; spin < kMaxBlockingSendSpins; ++spin) {
                        blocking_msg_spins_ += 1u;
                        if (!pending_dvd_callbacks_.empty()) {
                            flush_pending_callbacks(interp, ctx, mem);
                        }
                        const bool ran = run_worker_slices(interp, mem, 100000u);
                        if (!pending_dvd_callbacks_.empty()) {
                            flush_pending_callbacks(interp, ctx, mem);
                        }
                        it = msg_queues_.find(mq_va);
                        if (it != msg_queues_.end() && it->second.used_count < it->second.capacity) {
                            drained = true;
                            break;
                        }
                        if (!ran && pending_dvd_callbacks_.empty()) {
                            break;
                        }
                    }
                    if (!drained) {
                        blocking_msg_timeouts_ += 1u;
                        ngc::global_logger().logf(
                            ngc::LogLevel::Warn,
                            "HLE_THREAD",
                            "OSSendMessage(mq=0x%08X) blocking timeout/deadlock guard triggered",
                            mq_va);
                    }
                }
                if (it == msg_queues_.end() || it->second.used_count >= it->second.capacity) {
                    ctx.r[3] = 0u;
                    hle_return(ctx);
                    return true;
                }
            }
            auto& q = it->second;
            const int32_t idx = (q.first_index + q.used_count) % q.capacity;
            mem.write_u32(q.msg_array_va + static_cast<uint32_t>(idx) * 4u, msg);
            q.used_count += 1;
            const GuestThread* cur_sender = in_worker_slice_ ? find_guest_thread(active_thread_va_) : nullptr;
            for (auto& t : guest_threads_) {
                if (t.waiting_mq == mq_va) {
                    t.waiting_mq = 0u;
                    if (cur_sender != nullptr && t.priority < cur_sender->priority) {
                        thread_preempt_req_ = true;
                    }
                }
            }
            ctx.r[3] = 1u;
            hle_return(ctx);
            if (!in_worker_slice_) {
                run_worker_slices(interp, mem, 100000u);
            } else if (thread_preempt_req_) {
                ctx.thread_yield_requested = true;
            }
            return true;
        });
    }
    if (name == "OSReceiveMessage") {
        return bind([this, &interp](PPCContext& ctx, Memory& mem) {
            const uint32_t mq_va   = ctx.r[3];
            const uint32_t out_va  = ctx.r[4];
            const uint32_t flags   = ctx.r[5];
            auto it = msg_queues_.find(mq_va);
            if (it == msg_queues_.end() || it->second.used_count <= 0) {
                if ((flags & 1u) != 0u) {
                    if (in_worker_slice_) {
                        if (GuestThread* cur = find_guest_thread(active_thread_va_)) {
                            cur->waiting_mq = mq_va;
                            sync_thread_to_ram(*cur, mem, 4u);
                        }
                        // Leave ctx.pc at OSReceiveMessage entry to re-enter when woken
                        ctx.thread_yield_requested = true;
                        return true;
                    }
                    constexpr int kMaxBlockingReceiveSpins = 256;
                    bool received = false;
                    int spins_used = 0;
                    for (int spin = 0; spin < kMaxBlockingReceiveSpins; ++spin) {
                        spins_used = spin + 1;
                        blocking_msg_spins_ += 1u;
                        if (!pending_dvd_callbacks_.empty()) {
                            flush_pending_callbacks(interp, ctx, mem);
                        }
                        it = msg_queues_.find(mq_va);
                        if (it != msg_queues_.end() && it->second.used_count > 0) {
                            received = true;
                            break;
                        }
                        const bool ran = run_worker_slices(interp, mem, 100000u);
                        if (!pending_dvd_callbacks_.empty()) {
                            flush_pending_callbacks(interp, ctx, mem);
                        }
                        it = msg_queues_.find(mq_va);
                        if (it != msg_queues_.end() && it->second.used_count > 0) {
                            received = true;
                            break;
                        }
                        if (!ran && pending_dvd_callbacks_.empty()) {
                            break;
                        }
                    }
                    if (!received) {
                        blocking_msg_timeouts_ += 1u;
                        ngc::global_logger().logf(
                            ngc::LogLevel::Warn,
                            "HLE_THREAD",
                            "OSReceiveMessage(mq=0x%08X) blocking timeout/deadlock guard triggered after %d spin(s)",
                            mq_va, spins_used);
                    }
                }
                if (it == msg_queues_.end() || it->second.used_count <= 0) {
                    ctx.r[3] = 0u;
                    hle_return(ctx);
                    return true;
                }
            }
            auto& q = it->second;
            const uint32_t msg = mem.read_u32(q.msg_array_va + static_cast<uint32_t>(q.first_index) * 4u);
            if (out_va != 0u) mem.write_u32(out_va, msg);
            q.first_index = (q.first_index + 1) % q.capacity;
            q.used_count -= 1;
            ctx.r[3] = 1u;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "OSCreateAlarm") {
        return bind([this](PPCContext& ctx, Memory&) {
            HleAlarm a{};
            a.alarm_va = ctx.r[3];
            a.active   = false;
            alarms_[ctx.r[3]] = a;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "OSSetAlarm") {
        return bind([this](PPCContext& ctx, Memory&) {
            // OSSetAlarm(OSAlarm* alarm, OSTime tick(r5:r6), OSAlarmHandler handler(r7))
            if (ctx.tb_ticks > shared_tb_ticks_) shared_tb_ticks_ = ctx.tb_ticks;
            else ctx.tb_ticks = shared_tb_ticks_;
            HleAlarm& a = alarms_[ctx.r[3]];
            a.alarm_va   = ctx.r[3];
            a.fire_tick  = shared_tb_ticks_ + ((static_cast<uint64_t>(ctx.r[5]) << 32) | ctx.r[6]);
            a.handler_va = ctx.r[7];
            a.active     = true;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "OSCancelAlarm") {
        return bind([this](PPCContext& ctx, Memory&) {
            if (auto it = alarms_.find(ctx.r[3]); it != alarms_.end()) {
                it->second.active = false;
            }
            hle_return(ctx);
            return true;
        });
    }
    if (name == "OSGetTime" || name == "__OSGetSystemTime") {
        return bind([this](PPCContext& ctx, Memory&) {
            shared_tb_ticks_ = (std::max)(shared_tb_ticks_, ctx.tb_ticks) + 64ull;
            ctx.tb_ticks = shared_tb_ticks_;
            ctx.r[3] = static_cast<uint32_t>(shared_tb_ticks_ >> 32);
            ctx.r[4] = static_cast<uint32_t>(shared_tb_ticks_ & 0xFFFFFFFFu);
            hle_return(ctx);
            return true;
        });
    }
    if (name == "OSGetTick") {
        return bind([this](PPCContext& ctx, Memory&) {
            shared_tb_ticks_ = (std::max)(shared_tb_ticks_, ctx.tb_ticks) + 64ull;
            ctx.tb_ticks = shared_tb_ticks_;
            ctx.r[3] = static_cast<uint32_t>(shared_tb_ticks_ & 0xFFFFFFFFu);
            hle_return(ctx);
            return true;
        });
    }
    if (name == "OSDisableInterrupts") {
        return bind([](PPCContext& ctx, Memory&) {
            const uint32_t prev = (ctx.msr & 0x8000u) ? 1u : 0u;
            ctx.msr &= ~0x8000u;
            ctx.r[3] = prev;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "OSEnableInterrupts") {
        return bind([](PPCContext& ctx, Memory&) {
            const uint32_t prev = (ctx.msr & 0x8000u) ? 1u : 0u;
            ctx.msr |= 0x8000u;
            ctx.r[3] = prev;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "OSRestoreInterrupts") {
        return bind([](PPCContext& ctx, Memory&) {
            const uint32_t prev = (ctx.msr & 0x8000u) ? 1u : 0u;
            if (ctx.r[3] != 0u) ctx.msr |= 0x8000u;
            else                ctx.msr &= ~0x8000u;
            ctx.r[3] = prev;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "OSGetConsoleType") {
        return bind([](PPCContext& ctx, Memory&) { ctx.r[3] = 0x00000001u; hle_return(ctx); return true; });
    }
    if (name == "OSGetSoundMode" || name == "OSGetProgressiveMode") {
        return bind([](PPCContext& ctx, Memory&) { ctx.r[3] = 1u; hle_return(ctx); return true; });
    }
    if (name == "OSGetResetCode" || name == "OSGetResetButtonState") {
        return bind([](PPCContext& ctx, Memory&) { ctx.r[3] = 0u; hle_return(ctx); return true; });
    }
    if (name == "OSGetCurrentThread") {
        return bind([this](PPCContext& ctx, Memory&) {
            ctx.r[3] = active_thread_va_;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "OSCreateThread") {
        return bind([this](PPCContext& ctx, Memory& mem) {
            const uint32_t thread_va  = ctx.r[3];
            const uint32_t func_va    = ctx.r[4];
            const uint32_t arg_va     = ctx.r[5];
            const uint32_t stack_top  = ctx.r[6];
            const uint32_t stack_size = ctx.r[7];
            const int32_t  prio       = static_cast<int32_t>(ctx.r[8]);

            if (thread_va != 0u && mem.is_valid_range(thread_va, 0x318u)) {
                mem.zero_range(thread_va, 0x318u);
                mem.write_u16(thread_va + 0x2C8u, 2u);       // OS_THREAD_STATE_READY
                mem.write_u32(thread_va + 0x2D4u, 1u);       // suspend = 1
                mem.write_u32(thread_va + 0x2DCu, static_cast<uint32_t>(prio));
                mem.write_u32(thread_va + 0x304u, stack_top);
            }

            GuestThread* slot = find_guest_thread(thread_va);
            if (!slot) {
                guest_threads_.emplace_back();
                slot = &guest_threads_.back();
            } else if (slot->active && !slot->exited) {
                ngc::global_logger().logf(
                    ngc::LogLevel::Warn,
                    "HLE_THREAD",
                    "OSCreateThread overwriting active thread=0x%08X (prev_entry=0x%08X prev_pc=0x%08X)",
                    thread_va, slot->entry_va, slot->ctx.pc);
            }
            *slot = GuestThread{};
            slot->thread_va   = thread_va;
            slot->entry_va    = func_va;
            slot->stack_top   = stack_top;
            slot->stack_size  = stack_size;
            slot->priority    = prio;
            slot->suspend_cnt = 1;
            slot->active      = (func_va != 0u);
            slot->exited      = false;
            const uint32_t sp = (stack_top >= 16u) ? ((stack_top - 16u) & ~0xFu) : 0x817A0000u;
            slot->ctx.reset(func_va, sp, ctx.r[13], ctx.r[2]);
            slot->ctx.r[3] = arg_va;
            slot->ctx.lr   = 0u;

            ngc::global_logger().logf(
                ngc::LogLevel::Info,
                "HLE_THREAD",
                "OSCreateThread(thread=0x%08X entry=0x%08X arg=0x%08X stack=0x%08X size=0x%X prio=%d)",
                thread_va, func_va, arg_va, stack_top, stack_size, prio);

            ctx.r[3] = 1u;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "OSResumeThread") {
        return bind([this, &interp](PPCContext& ctx, Memory& mem) {
            const uint32_t thread_va = ctx.r[3];
            int32_t prev_suspend = 1;
            if (GuestThread* t = find_guest_thread(thread_va)) {
                prev_suspend = t->suspend_cnt;
                if (t->suspend_cnt > 0) t->suspend_cnt -= 1;
                sync_thread_to_ram(*t, mem, (t->suspend_cnt == 0) ? 2u : 4u);
                ngc::global_logger().logf(
                    ngc::LogLevel::Info,
                    "HLE_THREAD",
                    "OSResumeThread(thread=0x%08X entry=0x%08X prev_suspend=%d -> %d)",
                    t->thread_va, t->entry_va, prev_suspend, t->suspend_cnt);
            }
            ctx.r[3] = static_cast<uint32_t>(prev_suspend);
            hle_return(ctx);
            if (!in_worker_slice_) {
                run_worker_slices(interp, mem, 100000u);
            }
            return true;
        });
    }
    if (name == "OSSuspendThread") {
        return bind([this](PPCContext& ctx, Memory& mem) {
            const uint32_t thread_va = ctx.r[3];
            int32_t prev_suspend = 0;
            if (GuestThread* t = find_guest_thread(thread_va)) {
                prev_suspend = t->suspend_cnt;
                t->suspend_cnt += 1;
                sync_thread_to_ram(*t, mem, 2u);
            }
            ctx.r[3] = static_cast<uint32_t>(prev_suspend);
            hle_return(ctx);
            if (in_worker_slice_ && thread_va == active_thread_va_) {
                ctx.thread_yield_requested = true;
            }
            return true;
        });
    }
    if (name == "OSSleepThread") {
        return bind([this, &interp](PPCContext& ctx, Memory& mem) {
            const uint32_t tq_va = ctx.r[3];
            const uint32_t sp1 = mem.is_valid_range(ctx.r[1], 8u) ? mem.read_u32(ctx.r[1]) : 0u;
            const uint32_t lr1 = (sp1 != 0u && mem.is_valid_range(sp1 + 4u, 4u)) ? mem.read_u32(sp1 + 4u) : 0u;
            const uint32_t sp2 = (sp1 != 0u && mem.is_valid_range(sp1, 4u)) ? mem.read_u32(sp1) : 0u;
            const uint32_t lr2 = (sp2 != 0u && mem.is_valid_range(sp2 + 4u, 4u)) ? mem.read_u32(sp2 + 4u) : 0u;
            ngc::global_logger().logf(
                ngc::LogLevel::Debug,
                "HLE_THREAD",
                "OSSleepThread(tq=0x%08X thread=0x%08X lr=0x%08X lr1=0x%08X lr2=0x%08X)",
                tq_va, active_thread_va_, ctx.lr, lr1, lr2);
            hle_return(ctx);
            if (in_worker_slice_) {
                if (GuestThread* t = find_guest_thread(active_thread_va_)) {
                    t->waiting_tq = (tq_va != 0u) ? tq_va : 1u;
                }
                ctx.thread_yield_requested = true;
            } else {
                run_worker_slices(interp, mem, 100000u);
            }
            return true;
        });
    }
    if (name == "OSWakeupThread") {
        return bind([this, &interp](PPCContext& ctx, Memory& mem) {
            const uint32_t tq_va = ctx.r[3];
            uint32_t woken = 0u;
            for (auto& t : guest_threads_) {
                if (t.waiting_tq != 0u && (tq_va == 0u || t.waiting_tq == tq_va)) {
                    t.waiting_tq = 0u;
                    sync_thread_to_ram(t, mem, 2u);
                    woken += 1u;
                }
            }
            ngc::global_logger().logf(ngc::LogLevel::Debug, "HLE_THREAD", "OSWakeupThread(tq=0x%08X woken=%u)", tq_va, woken);
            hle_return(ctx);
            if (woken > 0u && !in_worker_slice_) {
                run_worker_slices(interp, mem, 100000u);
            }
            return true;
        });
    }
    if (name == "OSSetThreadPriority") {
        return bind([this](PPCContext& ctx, Memory& mem) {
            if (GuestThread* t = find_guest_thread(ctx.r[3])) {
                t->priority = static_cast<int32_t>(ctx.r[4]);
                sync_thread_to_ram(*t, mem, (t->suspend_cnt == 0 && !t->exited) ? 2u : (t->exited ? 8u : 4u));
            }
            ctx.r[3] = 1u;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "OSGetThreadPriority") {
        return bind([this](PPCContext& ctx, Memory&) {
            int32_t prio = 16;
            if (GuestThread* t = find_guest_thread(ctx.r[3])) prio = t->priority;
            ctx.r[3] = static_cast<uint32_t>(prio);
            hle_return(ctx);
            return true;
        });
    }
    if (name == "OSIsThreadTerminated") {
        return bind([this](PPCContext& ctx, Memory&) {
            uint32_t term = 1u;
            if (GuestThread* t = find_guest_thread(ctx.r[3])) term = t->exited ? 1u : 0u;
            ctx.r[3] = term;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "OSExitThread") {
        return bind([this](PPCContext& ctx, Memory& mem) {
            if (in_worker_slice_) {
                if (GuestThread* t = find_guest_thread(active_thread_va_)) {
                    t->exited = true;
                    sync_thread_to_ram(*t, mem, 8u);
                }
                ctx.thread_yield_requested = true;
                return true;
            }
            hle_return(ctx);
            return true;
        });
    }
    if (name == "OSCancelThread") {
        return bind([this](PPCContext& ctx, Memory& mem) {
            if (GuestThread* t = find_guest_thread(ctx.r[3])) {
                t->exited = true;
                t->active = false;
                sync_thread_to_ram(*t, mem, 8u);
            }
            hle_return(ctx);
            return true;
        });
    }
    if (name == "OSYieldThread") {
        return bind([this, &interp](PPCContext& ctx, Memory& mem) {
            hle_return(ctx);
            if (in_worker_slice_) {
                ctx.thread_yield_requested = true;
            } else {
                run_worker_slices(interp, mem, 100000u);
            }
            return true;
        });
    }
    if (name == "OSDisableScheduler" || name == "OSTryLockMutex") {
        return bind([](PPCContext& ctx, Memory&) { ctx.r[3] = 1u; hle_return(ctx); return true; });
    }
    if (name == "OSEnableScheduler") {
        return bind([](PPCContext& ctx, Memory&) { ctx.r[3] = 0u; hle_return(ctx); return true; });
    }
    if (name == "OSClearStack" || name == "OSInitMutex" || name == "OSLockMutex" ||
        name == "OSUnlockMutex" || name == "__OSUnlockAllMutex") {
        return bind([](PPCContext& ctx, Memory&) { hle_return(ctx); return true; });
    }

    // ---- OSRtc & OSFont Subsystem ----
    if (name == "__OSReadROM") {
        return bind([](PPCContext& ctx, Memory& mem) {
            const uint32_t dst = ctx.r[3];
            const uint32_t len = ctx.r[4];
            if (dst != 0u && len > 0u && len <= 0x00200000u && mem.is_valid_range(dst, len)) {
                mem.zero_range(dst, len);
            }
            hle_return(ctx);
            return true;
        });
    }
    if (name == "__OSLockSram" || name == "__OSLockSramEx") {
        return bind([this](PPCContext& ctx, Memory& mem) {
            init_sram_buffer(mem);
            ctx.r[3] = fake_sram_va_;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "__OSUnlockSram" || name == "__OSUnlockSramEx" || name == "__OSSyncSram") {
        return bind([](PPCContext& ctx, Memory&) { ctx.r[3] = 1u; hle_return(ctx); return true; });
    }
    if (name == "OSGetFontEncode") {
        return bind([](PPCContext& ctx, Memory&) { ctx.r[3] = 1u; hle_return(ctx); return true; }); // OS_FONT_ENCODE_SJIS
    }
    if (name == "OSLoadFont" || name == "OSInitFont") {
        return bind([](PPCContext& ctx, Memory& mem) {
            const uint32_t hdr_va = ctx.r[3];
            if (hdr_va == 0u) {
                // Size-query invocation: return required font buffer size (256 KB)
                ctx.r[3] = 0x00040000u;
                hle_return(ctx);
                return true;
            }
            if (mem.is_valid_range(hdr_va, 0x40u)) {
                mem.zero_range(hdr_va, 0x40u);
                mem.write_u16(hdr_va + 0x00u, 1u);       // fontType = SJIS
                mem.write_u16(hdr_va + 0x02u, 0x0020u);  // firstChar
                mem.write_u16(hdr_va + 0x04u, 0x007Eu);  // lastChar
                mem.write_u16(hdr_va + 0x06u, 0x003Fu);  // invalChar '?'
                mem.write_u16(hdr_va + 0x08u, 20u);      // ascent
                mem.write_u16(hdr_va + 0x0Au, 4u);       // descent
                mem.write_u16(hdr_va + 0x0Cu, 24u);      // width
                mem.write_u16(hdr_va + 0x0Eu, 28u);      // leading
                mem.write_u16(hdr_va + 0x10u, 24u);      // cellWidth
                mem.write_u16(hdr_va + 0x12u, 24u);      // cellHeight
                mem.write_u32(hdr_va + 0x14u, 0x10000u); // sheetSize
                mem.write_u16(hdr_va + 0x18u, 0u);       // sheetFormat (I4)
                mem.write_u16(hdr_va + 0x1Au, 16u);      // sheetColumn
                mem.write_u16(hdr_va + 0x1Cu, 16u);      // sheetRow
                mem.write_u16(hdr_va + 0x1Eu, 512u);     // sheetWidth
                mem.write_u16(hdr_va + 0x20u, 512u);     // sheetHeight
                mem.write_u16(hdr_va + 0x22u, 0x40u);    // widthTable offset
                mem.write_u32(hdr_va + 0x24u, hdr_va + 0x200u); // sheetImage
                mem.write_u32(hdr_va + 0x28u, 0x10000u); // sheetFullSize
            }
            ctx.r[3] = 1u;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "OSGetFontWidth") {
        return bind([](PPCContext& ctx, Memory& mem) {
            const uint32_t str_va    = ctx.r[3];
            const uint32_t width_va  = ctx.r[4];
            if (str_va == 0u || !mem.is_valid_range(str_va, 1u)) {
                if (width_va != 0u && mem.is_valid_range(width_va, 4u)) mem.write_u32(width_va, 0u);
                ctx.r[3] = str_va;
                hle_return(ctx);
                return true;
            }
            const uint8_t c0 = mem.read_u8(str_va);
            if (c0 == 0u) {
                if (width_va != 0u && mem.is_valid_range(width_va, 4u)) mem.write_u32(width_va, 0u);
                ctx.r[3] = str_va;
                hle_return(ctx);
                return true;
            }
            char ch_buf[2]{static_cast<char>(c0), '\0'};
            int char_len = 1;
            if (is_sjis_lead(c0) && mem.is_valid_range(str_va + 1u, 1u)) {
                const uint8_t c1 = mem.read_u8(str_va + 1u);
                if (c1 != 0u) {
                    ch_buf[1] = static_cast<char>(c1);
                    char_len  = 2;
                }
            }
            uint8_t dummy_gray[GdiFontGlyphHelper::kCellH][GdiFontGlyphHelper::kCellW]{};
            const int32_t adv_w = font_glyph_helper().rasterize_char(ch_buf, char_len, dummy_gray);
            if (width_va != 0u && mem.is_valid_range(width_va, 4u)) {
                mem.write_u32(width_va, static_cast<uint32_t>(adv_w));
            }
            ctx.r[3] = str_va + static_cast<uint32_t>(char_len);
            hle_return(ctx);
            return true;
        });
    }
    if (name == "OSGetFontTexel") {
        return bind([this](PPCContext& ctx, Memory& mem) {
            // char* OSGetFontTexel(const char* str(r3), void* image(r4), s32 pos(r5), s32 stride(r6), s32* width(r7))
            const uint32_t str_va   = ctx.r[3];
            const uint32_t image_va = ctx.r[4];
            const int32_t  pos_x    = static_cast<int32_t>(ctx.r[5]);
            const int32_t  stride   = static_cast<int32_t>(ctx.r[6]);
            const uint32_t width_va = ctx.r[7];

            if (str_va == 0u || !mem.is_valid_range(str_va, 1u)) {
                if (width_va != 0u && mem.is_valid_range(width_va, 4u)) mem.write_u32(width_va, 0u);
                ctx.r[3] = str_va;
                hle_return(ctx);
                return true;
            }
            const uint8_t c0 = mem.read_u8(str_va);
            if (c0 == 0u) {
                if (width_va != 0u && mem.is_valid_range(width_va, 4u)) mem.write_u32(width_va, 0u);
                ctx.r[3] = str_va;
                hle_return(ctx);
                return true;
            }

            // Notify L10n tracker & resolve true in-place translation on start-of-string
            if (str_va != last_font_next_va_) {
                active_font_codepoints_.clear();
                active_font_cp_idx_ = 0u;
                active_font_orig_end_va_ = 0u;
                const std::string raw_sjis = mem.read_cstring(str_va, 160u);
                if (!raw_sjis.empty()) {
                    const std::string utf8 = cp932_to_utf8(raw_sjis);
                    if (on_font_draw_) {
                        on_font_draw_(utf8, str_va, image_va);
                    }
                    if (on_font_translate_) {
                        const std::string tr = on_font_translate_(utf8);
                        if (!tr.empty() && tr != utf8) {
                            size_t idx = 0u;
                            while (idx < tr.size()) {
                                const uint8_t b0 = static_cast<uint8_t>(tr[idx]);
                                uint32_t cp = 0u;
                                size_t adv = 1u;
                                if ((b0 & 0x80u) == 0u) {
                                    cp = b0;
                                    adv = 1u;
                                } else if ((b0 & 0xE0u) == 0xC0u && idx + 1u < tr.size()) {
                                    cp = ((b0 & 0x1Fu) << 6) | (static_cast<uint8_t>(tr[idx + 1u]) & 0x3Fu);
                                    adv = 2u;
                                } else if ((b0 & 0xF0u) == 0xE0u && idx + 2u < tr.size()) {
                                    cp = ((b0 & 0x0Fu) << 12) |
                                         ((static_cast<uint8_t>(tr[idx + 1u]) & 0x3Fu) << 6) |
                                         (static_cast<uint8_t>(tr[idx + 2u]) & 0x3Fu);
                                    adv = 3u;
                                } else if ((b0 & 0xF8u) == 0xF0u && idx + 3u < tr.size()) {
                                    cp = ((b0 & 0x07u) << 18) |
                                         ((static_cast<uint8_t>(tr[idx + 1u]) & 0x3Fu) << 12) |
                                         ((static_cast<uint8_t>(tr[idx + 2u]) & 0x3Fu) << 6) |
                                         (static_cast<uint8_t>(tr[idx + 3u]) & 0x3Fu);
                                    adv = 4u;
                                }
                                if (cp != 0u && cp != '\r' && cp != '\n') {
                                    active_font_codepoints_.push_back(cp);
                                }
                                idx += adv;
                            }
                            // Count original Shift-JIS character slots so we never exceed the game's allocated glyph array
                            size_t orig_char_count = 0u;
                            for (size_t si = 0u; si < raw_sjis.size(); ) {
                                const uint8_t sb = static_cast<uint8_t>(raw_sjis[si]);
                                si += (is_sjis_lead(sb) && (si + 1u < raw_sjis.size())) ? 2u : 1u;
                                ++orig_char_count;
                            }
                            if (orig_char_count > 0u && active_font_codepoints_.size() > orig_char_count) {
                                active_font_codepoints_.resize(orig_char_count);
                            }
                            if (!active_font_codepoints_.empty()) {
                                active_font_orig_end_va_ = str_va + static_cast<uint32_t>(raw_sjis.size());
                            }
                        }
                    }
                    if (logged_font_strings_.size() < 30u && logged_font_strings_.insert(raw_sjis).second) {
                        ngc::global_logger().logf(
                            ngc::LogLevel::Info,
                            "HLE_FONT",
                            "String #%zu (va=0x%08X): \"%s\" (in_place_cp=%zu)",
                            logged_font_strings_.size(),
                            str_va,
                            utf8.c_str(),
                            active_font_codepoints_.size());
                    }
                }
            }

            char ch_buf[2]{static_cast<char>(c0), '\0'};
            int char_len = 1;
            if (is_sjis_lead(c0) && mem.is_valid_range(str_va + 1u, 1u)) {
                const uint8_t c1 = mem.read_u8(str_va + 1u);
                if (c1 != 0u) {
                    ch_buf[1] = static_cast<char>(c1);
                    char_len  = 2;
                }
            }

            uint8_t gray[GdiFontGlyphHelper::kCellH][GdiFontGlyphHelper::kCellW]{};
            int32_t adv_w = 12;
            uint32_t next_va = str_va + static_cast<uint32_t>(char_len);
            const bool translated = active_font_cp_idx_ < active_font_codepoints_.size();
            if (translated) {
                const uint32_t cp = active_font_codepoints_[active_font_cp_idx_++];
                adv_w = font_glyph_helper().rasterize_codepoint(cp, gray);
                if (active_font_cp_idx_ >= active_font_codepoints_.size()) {
                    next_va = (active_font_orig_end_va_ != 0u) ? active_font_orig_end_va_ : (str_va + static_cast<uint32_t>(char_len));
                    active_font_codepoints_.clear();
                    active_font_cp_idx_ = 0u;
                    active_font_orig_end_va_ = 0u;
                } else if (active_font_orig_end_va_ != 0u && next_va >= active_font_orig_end_va_) {
                    // Hold before null terminator until all translated glyphs have been emitted
                    next_va = str_va;
                }
            } else {
                adv_w = font_glyph_helper().rasterize_char(ch_buf, char_len, gray);
            }
            if (image_va != 0u) {
                write_i4_glyph_to_mem(mem, image_va, pos_x, stride, gray);
                if (translated && pos_x >= 0 && mem.is_valid_range(image_va, 1u)) {
                    ++translated_font_texels_;
                }
            }
            if (width_va != 0u && mem.is_valid_range(width_va, 4u)) {
                mem.write_u32(width_va, static_cast<uint32_t>(adv_w));
            }

            font_texel_calls_ += 1u;
            if (font_texel_calls_ <= 5u) {
                ngc::global_logger().logf(
                    ngc::LogLevel::Info,
                    "HLE_FONT",
                    "OSGetFontTexel #%u str=0x%08X len=%d img=0x%08X pos=%d stride=%d wptr=0x%08X adv=%d",
                    font_texel_calls_, str_va, char_len, image_va, pos_x, stride, width_va, adv_w);
            }

            last_font_next_va_ = next_va;
            ctx.r[3] = next_va;
            hle_return(ctx);
            return true;
        });
    }

    if (name == "OSRegisterVersion" || name == "OSRegisterResetFunction" || name == "OSSetErrorHandler" ||
        name == "DCFlushRange" || name == "DCInvalidateRange" || name == "DCStoreRange" ||
        name == "DCFlushRangeNoSync" || name == "DCStoreRangeNoSync" || name == "ICInvalidateRange" ||
        name == "DCEnable" || name == "ICEnable" || name == "ICFlashInvalidate" ||
        name == "__LCEnable" || name == "LCEnable" || name == "LCDisable" || name == "L2GlobalInvalidate" ||
        name == "__OSCacheInit" || name == "__OSInitMemoryProtection" || name == "__OSInitSram" ||
        name == "__OSThreadInit" || name == "__OSInterruptInit" || name == "__OSContextInit" ||
        name == "__OSInitAudioSystem" || name == "OSInitAlarm" || name == "OSInitThreadQueue" ||
        name == "OSSetSoundMode" || name == "OSSetProgressiveMode") {
        return bind([](PPCContext& ctx, Memory&) { hle_return(ctx); return true; });
    }
    if (name == "LCQueueWait" || name == "LCQueueLength") {
        return bind([](PPCContext& ctx, Memory&) { ctx.r[3] = 0u; hle_return(ctx); return true; });
    }
    if (name == "LCStoreBlocks" || name == "LCLoadBlocks") {
        const bool is_store = (name == "LCStoreBlocks");
        return bind([is_store](PPCContext& ctx, Memory& mem) {
            const uint32_t dst_va = ctx.r[3];
            const uint32_t src_va = ctx.r[4];
            uint32_t blocks = ctx.r[5] & 0x7Fu;
            if (blocks == 0u) blocks = 128u;
            const size_t nbytes = static_cast<size_t>(blocks) * 32u;
            std::vector<uint8_t> tmp(nbytes, 0u);
            if (mem.read_bytes(src_va, tmp.data(), nbytes)) {
                mem.write_bytes(dst_va, tmp.data(), nbytes);
            }
            (void)is_store;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "LCStoreData" || name == "LCLoadData") {
        return bind([](PPCContext& ctx, Memory& mem) {
            const uint32_t dst_va = ctx.r[3];
            const uint32_t src_va = ctx.r[4];
            const uint32_t nbytes = ctx.r[5];
            if (nbytes > 0u && nbytes <= 0x00100000u) {
                std::vector<uint8_t> tmp(nbytes, 0u);
                if (mem.read_bytes(src_va, tmp.data(), nbytes)) {
                    mem.write_bytes(dst_va, tmp.data(), nbytes);
                }
            }
            ctx.r[3] = (nbytes + 31u) / 32u;
            hle_return(ctx);
            return true;
        });
    }

    // ---- DVD Subsystem (backed by IsoStreamReader) ----
    if (name == "DVDInit" || name == "__DVDFSInit" || name == "__fstLoad" || name == "DVDResume") {
        return bind([](PPCContext& ctx, Memory&) {
            ngc::global_logger().log(ngc::LogLevel::Info, "HLE_DVD", "DVD subsystem initialized");
            hle_return(ctx);
            return true;
        });
    }
    if (name == "DVDConvertPathToEntrynum") {
        return bind([this](PPCContext& ctx, Memory& mem) {
            const std::string path = mem.read_cstring(ctx.r[3], 256u);
            const int32_t ent = iso_.find_entrynum(path);
            if (ent < 0) {
                const uint32_t sp1 = mem.is_valid_range(ctx.r[1], 8u) ? mem.read_u32(ctx.r[1]) : 0u;
                const uint32_t lr1 = (sp1 != 0u && mem.is_valid_range(sp1 + 4u, 4u)) ? mem.read_u32(sp1 + 4u) : 0u;
                const uint32_t sp2 = (sp1 != 0u && mem.is_valid_range(sp1, 4u)) ? mem.read_u32(sp1) : 0u;
                const uint32_t lr2 = (sp2 != 0u && mem.is_valid_range(sp2 + 4u, 4u)) ? mem.read_u32(sp2 + 4u) : 0u;
                const uint32_t sp3 = (sp2 != 0u && mem.is_valid_range(sp2, 4u)) ? mem.read_u32(sp2) : 0u;
                const uint32_t lr3 = (sp3 != 0u && mem.is_valid_range(sp3 + 4u, 4u)) ? mem.read_u32(sp3 + 4u) : 0u;
                const uint32_t sp4 = (sp3 != 0u && mem.is_valid_range(sp3, 4u)) ? mem.read_u32(sp3) : 0u;
                const uint32_t lr4 = (sp4 != 0u && mem.is_valid_range(sp4 + 4u, 4u)) ? mem.read_u32(sp4 + 4u) : 0u;
                ngc::global_logger().logf(
                    ngc::LogLevel::Warn,
                    "HLE_DVD",
                    "DVDConvertPathToEntrynum('%s' ptr=0x%08X) -> %d (lr=0x%08X lr1=0x%08X lr2=0x%08X lr3=0x%08X lr4=0x%08X)",
                    path.c_str(), ctx.r[3], ent, ctx.lr, lr1, lr2, lr3, lr4);
            } else {
                ngc::global_logger().logf(ngc::LogLevel::Debug, "HLE_DVD", "DVDConvertPathToEntrynum('%s') -> %d", path.c_str(), ent);
            }
            ctx.r[3] = static_cast<uint32_t>(ent);
            hle_return(ctx);
            return true;
        });
    }
    if (name == "DVDFastOpen") {
        return bind([this](PPCContext& ctx, Memory& mem) {
            const int32_t ent = static_cast<int32_t>(ctx.r[3]);
            const uint32_t fi_va = ctx.r[4];
            const IsoFileEntry* fe = iso_.get_file_by_entrynum(ent);
            if (!fe || fi_va == 0u) {
                ctx.r[3] = 0u;
            } else {
                // Dolphin DVDFileInfo: +0x0C cb.state, +0x30 startAddr, +0x34 length
                mem.write_u32(fi_va + 0x0Cu, 0u);
                mem.write_u32(fi_va + 0x30u, fe->disc_offset);
                mem.write_u32(fi_va + 0x34u, fe->size_bytes);
                open_files_[fi_va] = HleDvdOpenFile{ent, fe->disc_offset, fe->size_bytes, fe->path};
                ctx.r[3] = 1u;
                if (dvd_reads_ < 20u) {
                    ngc::global_logger().logf(ngc::LogLevel::Info, "HLE_DVD", "DVDFastOpen(%d -> '%s', size=%u)", ent, fe->path.c_str(), fe->size_bytes);
                }
            }
            hle_return(ctx);
            return true;
        });
    }
    if (name == "DVDOpen") {
        return bind([this](PPCContext& ctx, Memory& mem) {
            const std::string path = mem.read_cstring(ctx.r[3], 256u);
            const uint32_t fi_va = ctx.r[4];
            const int32_t ent = iso_.find_entrynum(path);
            const IsoFileEntry* fe = iso_.get_file_by_entrynum(ent);
            if (!fe || fi_va == 0u) {
                ctx.r[3] = 0u;
            } else {
                mem.write_u32(fi_va + 0x0Cu, 0u);
                mem.write_u32(fi_va + 0x30u, fe->disc_offset);
                mem.write_u32(fi_va + 0x34u, fe->size_bytes);
                open_files_[fi_va] = HleDvdOpenFile{ent, fe->disc_offset, fe->size_bytes, fe->path};
                ctx.r[3] = 1u;
            }
            ngc::global_logger().logf(
                (dvd_reads_ < 20u) ? ngc::LogLevel::Info : ngc::LogLevel::Debug,
                "HLE_DVD",
                "DVDOpen('%s') -> %u", path.c_str(), ctx.r[3]);
            hle_return(ctx);
            return true;
        });
    }
    if (name == "DVDClose") {
        return bind([this](PPCContext& ctx, Memory&) {
            if (movie_audio_file_ && movie_audio_file_ == ctx.r[3]) {
                audio_.set_movie_dma_rate(0u);
                movie_audio_file_ = 0u;
            }
            open_files_.erase(ctx.r[3]);
            ctx.r[3] = 1u;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "DVDReadAsyncPrio" || name == "DVDReadPrio" || name == "DVDRead") {
        const bool is_async = (name == "DVDReadAsyncPrio");
        return bind([this, &interp, is_async](PPCContext& ctx, Memory& mem) {
            const uint32_t fi_va  = ctx.r[3];
            const uint32_t dst_va = ctx.r[4];
            const uint32_t len    = ctx.r[5];
            const uint32_t offset = ctx.r[6];
            const uint32_t cb_va  = is_async ? ctx.r[7] : 0u;
            std::vector<uint8_t> data;
            std::string file_label = "<raw>";
            if (auto it = open_files_.find(fi_va); it != open_files_.end()) {
                data = iso_.read_file_slice(it->second.entrynum, offset, len);
                file_label = it->second.path;
            } else if (mem.is_valid_range(fi_va + 0x30u, 8u)) {
                const uint32_t disc_off = mem.read_u32(fi_va + 0x30u);
                data = iso_.read_slice(disc_off + offset, len);
            }
            const uint32_t got = static_cast<uint32_t>(data.size());
            if (offset == 0u && file_label.ends_with(".h4m")) {
                if (auto header = vj::media::parse_h4m_header_prefix(data); header && header->audio_channels) {
                    movie_audio_file_ = fi_va;
                    audio_.set_movie_dma_rate(header->audio_sample_rate);
                }
            }
            if (got > 0u) {
                mem.write_bytes(dst_va, data.data(), got);
            }
            if (mem.is_valid_range(fi_va, 0x38u)) {
                mem.write_u32(fi_va + 0x0Cu, 0u);  // DVD_STATE_END
                mem.write_u32(fi_va + 0x20u, got); // transferredSize
            }
            dvd_reads_      += 1u;
            dvd_bytes_read_ += got;
            ngc::global_logger().logf(
                (dvd_reads_ <= 20u) ? ngc::LogLevel::Info : ngc::LogLevel::Debug,
                "HLE_DVD",
                "DVDRead #%u '%s' off=0x%X len=%u -> dst=0x%08X got=%u cb=0x%08X",
                dvd_reads_, file_label.c_str(), offset, len, dst_va, got, cb_va);
            if (is_async && cb_va != 0u) {
                pending_dvd_callbacks_.push_back({cb_va, got, fi_va});
            }
            ctx.r[3] = is_async ? 1u : got;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "DVDReadAbsAsyncPrio") {
        return bind([this](PPCContext& ctx, Memory& mem) {
            const uint32_t cb_blk   = ctx.r[3];
            const uint32_t dst_va   = ctx.r[4];
            const uint32_t len      = ctx.r[5];
            const uint32_t disc_off = ctx.r[6];
            const uint32_t cb_va    = ctx.r[7];
            const auto data = iso_.read_slice(disc_off, len);
            const uint32_t got = static_cast<uint32_t>(data.size());
            if (got > 0u) {
                mem.write_bytes(dst_va, data.data(), got);
            }
            if (mem.is_valid_range(cb_blk, 0x30u)) {
                mem.write_u32(cb_blk + 0x0Cu, 0u);
                mem.write_u32(cb_blk + 0x20u, got);
            }
            dvd_reads_      += 1u;
            dvd_bytes_read_ += got;
            if (dvd_reads_ <= 20u) {
                ngc::global_logger().logf(
                    ngc::LogLevel::Info,
                    "HLE_DVD",
                    "DVDReadAbs #%u disc_off=0x%X len=%u -> dst=0x%08X got=%u cb=0x%08X",
                    dvd_reads_, disc_off, len, dst_va, got, cb_va);
            }
            if (cb_va != 0u) {
                pending_dvd_callbacks_.push_back({cb_va, got, cb_blk});
            }
            ctx.r[3] = 1u;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "DVDGetCommandBlockStatus") {
        return bind([this, &interp](PPCContext& ctx, Memory& mem) {
            flush_pending_callbacks(interp, ctx, mem);
            uint32_t st = 0u;
            if (mem.is_valid_range(ctx.r[3], 0x10u)) {
                st = mem.read_u32(ctx.r[3] + 0x0Cu);
            }
            ctx.r[3] = st;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "DVDGetDriveStatus") {
        return bind([](PPCContext& ctx, Memory&) { ctx.r[3] = 0u; hle_return(ctx); return true; });
    }
    if (name == "DVDGetCurrentDiskID") {
        return bind([](PPCContext& ctx, Memory&) { ctx.r[3] = 0x80000000u; hle_return(ctx); return true; });
    }
    if (name == "DVDSetAutoInvalidation" || name == "DVDCancel" || name == "DVDCancelAllAsync") {
        return bind([](PPCContext& ctx, Memory&) { ctx.r[3] = 1u; hle_return(ctx); return true; });
    }

    // ---- VI Subsystem ----
    if (name == "VIInit") {
        return bind([this](PPCContext& ctx, Memory&) {
            vi_.initialized = true;
            ngc::global_logger().log(ngc::LogLevel::Info, "HLE_VI", "VIInit() completed");
            hle_return(ctx);
            return true;
        });
    }
    if (name == "VIConfigure") {
        return bind([this](PPCContext& ctx, Memory& mem) {
            const uint32_t rmode_va = ctx.r[3];
            if (mem.is_valid_range(rmode_va, 12u)) {
                const uint16_t fb_w  = mem.read_u16(rmode_va + 4u);
                const uint16_t xfb_h = mem.read_u16(rmode_va + 8u);
                if (fb_w >= 160u && fb_w <= 1280u) vi_.fb_width = fb_w;
                if (xfb_h >= 120u && xfb_h <= 960u) vi_.xfb_height = xfb_h;
            }
            hle_return(ctx);
            return true;
        });
    }
    if (name == "VISetNextFrameBuffer") {
        return bind([this](PPCContext& ctx, Memory&) {
            vi_.xfb_vaddr = ctx.r[3];
            hle_return(ctx);
            return true;
        });
    }
    if (name == "VIFlush") {
        return bind([](PPCContext& ctx, Memory&) { hle_return(ctx); return true; });
    }
    if (name == "VISetBlack") {
        return bind([this](PPCContext& ctx, Memory&) {
            vi_.black = (ctx.r[3] != 0u);
            hle_return(ctx);
            return true;
        });
    }
    if (name == "VIWaitForRetrace") {
        return bind([this, &interp](PPCContext& ctx, Memory& mem) {
            if (in_worker_slice_) {
                hle_return(ctx);
                ctx.thread_yield_requested = true;
                return true;
            }
            // Advance hardware 40.5 MHz TimeBase by one 60 Hz frame (~675,000 ticks)
            shared_tb_ticks_ = (std::max)(shared_tb_ticks_, ctx.tb_ticks) + kGcTicksPerFrame60Hz;
            ctx.tb_ticks = shared_tb_ticks_;
            flush_pending_callbacks(interp, ctx, mem);
            std::vector<uint32_t> fired_alarm_keys;
            for (const auto& kv : alarms_) {
                if (kv.second.active && kv.second.handler_va != 0u && shared_tb_ticks_ >= kv.second.fire_tick) {
                    fired_alarm_keys.push_back(kv.first);
                }
            }
            for (uint32_t key : fired_alarm_keys) {
                auto it = alarms_.find(key);
                if (it != alarms_.end() && it->second.active && it->second.handler_va != 0u) {
                    it->second.active = false;
                    const uint32_t handler_va = it->second.handler_va;
                    const uint32_t alarm_va   = it->second.alarm_va;
                    invoke_guest_callback(interp, ctx, mem, handler_va, alarm_va, 0u);
                }
            }
            run_worker_slices(interp, mem, 100000u);
            if (shared_tb_ticks_ > ctx.tb_ticks) {
                ctx.tb_ticks = shared_tb_ticks_;
            }
            if (vi_pre_retrace_cb_va_ != 0u) {
                invoke_guest_callback(interp, ctx, mem, vi_pre_retrace_cb_va_, vi_.retrace_cnt, 0u);
            }
            vi_.retrace_cnt += 1u;
            const bool presented = present_gx_retrace_ && present_gx_retrace_(vi_);
            if (on_retrace_) {
                const uint8_t* pixels = nullptr;
                const size_t size = size_t(vi_.fb_width) * vi_.xfb_height * 2u;
                if (may_reuse_xfb_ && !presented && !vi_.black && vi_.fb_width <= 1280u &&
                    vi_.xfb_height <= 960u && size && (vi_.xfb_vaddr & 0xBE000000u) == kGcRamBase &&
                    mem.is_valid_range(vi_.xfb_vaddr, size)) {
                    pixels = std::as_const(mem).raw_ram() + (vi_.xfb_vaddr & 0x01FFFFFFu);
                }
                const bool duplicate = pixels && previous_xfb_width_ == vi_.fb_width &&
                    previous_xfb_.size() == size && may_reuse_xfb_() && std::memcmp(previous_xfb_.data(), pixels, size) == 0;
                const bool defer = pixels && !duplicate && may_defer_xfb_ && may_defer_xfb_();
                const bool has_live = !presented && !vi_.black && !duplicate && !defer &&
                    convert_gc_xfb_yuy2_to_rgba8(mem, vi_.xfb_vaddr, vi_.fb_width, vi_.xfb_height, xfb_rgba_scratch_);
                on_retrace_(vi_, xfb_rgba_scratch_, has_live);
                if (!duplicate && !defer) {
                    if (has_live && pixels) {
                        previous_xfb_.assign(pixels, pixels + size);
                        previous_xfb_width_ = vi_.fb_width;
                    } else {
                        previous_xfb_.clear();
                    }
                }
            }
            if (vi_post_retrace_cb_va_ != 0u) {
                invoke_guest_callback(interp, ctx, mem, vi_post_retrace_cb_va_, vi_.retrace_cnt, 0u);
            }
            ctx.frame_yield_requested = true;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "VIGetRetraceCount") {
        return bind([this](PPCContext& ctx, Memory&) {
            ctx.r[3] = vi_.retrace_cnt;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "VISetPreRetraceCallback") {
        return bind([this](PPCContext& ctx, Memory&) {
            const uint32_t prev = vi_pre_retrace_cb_va_;
            vi_pre_retrace_cb_va_ = ctx.r[3];
            ctx.r[3] = prev;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "VISetPostRetraceCallback") {
        return bind([this](PPCContext& ctx, Memory&) {
            const uint32_t prev = vi_post_retrace_cb_va_;
            vi_post_retrace_cb_va_ = ctx.r[3];
            ctx.r[3] = prev;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "VIGetTvFormat") {
        return bind([](PPCContext& ctx, Memory&) { ctx.r[3] = 0u; hle_return(ctx); return true; });
    }
    if (name == "VIGetDTVStatus") {
        return bind([this](PPCContext& ctx, Memory&) { ctx.r[3] = skip_progscan_prompt_ ? 0u : 1u; hle_return(ctx); return true; });
    }
    if (name == "VIGetNextField") {
        return bind([this](PPCContext& ctx, Memory&) { ctx.r[3] = vi_.retrace_cnt & 1u; hle_return(ctx); return true; });
    }
    if (name == "VIGetCurrentLine") {
        return bind([this](PPCContext& ctx, Memory&) { ctx.r[3] = (vi_.retrace_cnt * 13u) % 263u; hle_return(ctx); return true; });
    }

    // ---- PAD Subsystem (wired to MCP inject_pad) ----
    if (name == "PADInit" || name == "PADReset" || name == "PADRecalibrate") {
        return bind([](PPCContext& ctx, Memory&) { ctx.r[3] = 1u; hle_return(ctx); return true; });
    }
    if (name == "PADClamp" || name == "PADSetSamplingCallback") {
        return bind([](PPCContext& ctx, Memory&) { ctx.r[3] = 0u; hle_return(ctx); return true; });
    }
    if (name == "PADControlMotor") {
        return bind([this](PPCContext& ctx, Memory&) {
            const uint32_t port    = ctx.r[3];
            const uint32_t cmd_raw = ctx.r[4];
            if (port < 4u) {
                const PadMotorCommand cmd = (cmd_raw == 1u)
                    ? PadMotorCommand::Rumble
                    : ((cmd_raw == 2u) ? PadMotorCommand::StopHard : PadMotorCommand::Stop);
                last_motor_cmd_[port] = cmd;
                XInputRumbleOutput rumble{};
                if (input_mapper_ != nullptr) {
                    input_mapper_->set_motor_command(port, cmd);
                    rumble = input_mapper_->step_rumble_frame(port);
                } else if (cmd == PadMotorCommand::Rumble) {
                    rumble.left_motor_speed  = 65535u;
                    rumble.right_motor_speed = 49151u;
                }
                last_rumble_[port] = rumble;
                if (on_pad_motor_) {
                    on_pad_motor_(port, cmd, rumble);
                }
            }
            ctx.r[3] = 0u;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "PADRead") {
        return bind([this](PPCContext& ctx, Memory& mem) {
            const uint32_t status_va = ctx.r[3];
            if (mem.is_valid_range(status_va, 48u)) {
                for (uint32_t i = 0; i < 4u; ++i) {
                    const uint32_t base = status_va + i * 12u;
                    const auto& p = pads_[i];
                    if (input_mapper_ != nullptr) {
                        VirtualPadOverride ov{};
                        const bool has_mcp = (p.buttons != 0u || p.stick_x != 0 || p.stick_y != 0 ||
                                              p.cstick_x != 0 || p.cstick_y != 0 ||
                                              p.trigger_l != 0u || p.trigger_r != 0u);
                        if (has_mcp) {
                            ov.active            = true;
                            ov.button_mask_or    = p.buttons;
                            ov.override_stick    = (p.stick_x != 0 || p.stick_y != 0);
                            ov.stick_x           = p.stick_x;
                            ov.stick_y           = p.stick_y;
                            ov.override_substick = (p.cstick_x != 0 || p.cstick_y != 0);
                            ov.substick_x        = p.cstick_x;
                            ov.substick_y        = p.cstick_y;
                            ov.override_triggers = (p.trigger_l != 0u || p.trigger_r != 0u);
                            ov.trigger_left      = p.trigger_l;
                            ov.trigger_right     = p.trigger_r;
                        }
                        GcPadStatus st = input_mapper_->map_frame(
                            live_xinput_[i], live_keyboard_[i], ov.active ? &ov : nullptr);
                        st.err = (i == 0u || live_xinput_[i].connected || has_mcp) ? 0 : -1;
                        const auto raw = VjInputMapper::serialize_pad_status_be(st);
                        mem.write_bytes(base, raw.data(), raw.size());
                    } else {
                        mem.write_u16(base + 0u, p.buttons);
                        mem.write_u8(base + 2u, static_cast<uint8_t>(p.stick_x));
                        mem.write_u8(base + 3u, static_cast<uint8_t>(p.stick_y));
                        mem.write_u8(base + 4u, static_cast<uint8_t>(p.cstick_x));
                        mem.write_u8(base + 5u, static_cast<uint8_t>(p.cstick_y));
                        mem.write_u8(base + 6u, p.trigger_l);
                        mem.write_u8(base + 7u, p.trigger_r);
                        mem.write_u8(base + 8u, 0u);
                        mem.write_u8(base + 9u, 0u);
                        // Port 0 always connected; ports 1..3 connected if any input injected
                        const int8_t err = (i == 0u || p.buttons != 0u) ? 0 : -1;
                        mem.write_u8(base + 10u, static_cast<uint8_t>(err));
                        mem.write_u8(base + 11u, 0u);
                    }
                }
            }
            ctx.r[3] = 0u;
            hle_return(ctx);
            return true;
        });
    }

    // ---- HVQM4 (.h4m) FMV Subsystem -> H4mPlayer Bridge (DEC-022 4:3 masked presentation) ----
    if (name == "HVQM4Init" || name == "HVQM4InitSeqObj" || name == "HVQM4OpenSeq") {
        const bool is_open = (name == "HVQM4OpenSeq" || name == "HVQM4InitSeqObj");
        return bind([this, is_open](PPCContext& ctx, Memory& mem) {
            h4m_stats_.init_calls += 1u;
            if (is_open) {
                h4m_stats_.open_calls += 1u;
            }
            uint32_t w = 640u;
            uint32_t h = 480u;
            if (h4m_player_ != nullptr && h4m_player_->is_open() &&
                h4m_player_->seq_obj().width > 0u && h4m_player_->seq_obj().height > 0u) {
                w = h4m_player_->seq_obj().width;
                h = h4m_player_->seq_obj().height;
            } else {
                const uint32_t hdr_va = ctx.r[4];
                if (hdr_va != 0u && mem.is_valid_range(hdr_va, 4u)) {
                    const uint16_t hw = mem.read_u16(hdr_va + 0u);
                    const uint16_t hh = mem.read_u16(hdr_va + 2u);
                    if (hw >= 16u && hw <= 1024u && hh >= 16u && hh <= 1024u) {
                        w = hw;
                        h = hh;
                    }
                }
            }
            h4m_stats_.last_width  = w;
            h4m_stats_.last_height = h;
            h4m_stats_.seq_active  = true;
            h4m_next_pts_usec_     = 0ull;
            h4m_frame_rgba_scratch_.assign(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u, 0u);
            for (size_t i = 3u; i < h4m_frame_rgba_scratch_.size(); i += 4u) {
                h4m_frame_rgba_scratch_[i] = 255u;
            }
            ctx.r[3] = 0u;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "HVQM4BuffSize") {
        return bind([this](PPCContext& ctx, Memory&) {
            const uint32_t w = (h4m_stats_.last_width > 0u) ? h4m_stats_.last_width : 640u;
            const uint32_t h = (h4m_stats_.last_height > 0u) ? h4m_stats_.last_height : 480u;
            ctx.r[3] = w * h * 2u;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "HVQM4DecodeIpic" || name == "HVQM4DecodePpic" || name == "HVQM4DecodeBpic") {
        const uint32_t pic_kind = (name == "HVQM4DecodeIpic") ? 0u : ((name == "HVQM4DecodePpic") ? 1u : 2u);
        return bind([this, pic_kind](PPCContext& ctx, Memory&) {
            if (pic_kind == 0u) h4m_stats_.decode_ipic_calls += 1u;
            else if (pic_kind == 1u) h4m_stats_.decode_ppic_calls += 1u;
            else h4m_stats_.decode_bpic_calls += 1u;

            uint32_t w = (h4m_stats_.last_width > 0u) ? h4m_stats_.last_width : 640u;
            uint32_t h = (h4m_stats_.last_height > 0u) ? h4m_stats_.last_height : 480u;
            const std::vector<uint8_t>* frame_ptr = &h4m_frame_rgba_scratch_;

            if (h4m_player_ != nullptr && h4m_player_->is_open()) {
                h4m_pcm_scratch_.clear();
                (void)h4m_player_->step_to_time_usec(h4m_next_pts_usec_, h4m_pcm_scratch_);
                const uint32_t step_us = (h4m_player_->seq_obj().usec_per_frame > 0u)
                    ? h4m_player_->seq_obj().usec_per_frame
                    : 33367u;
                h4m_next_pts_usec_ += step_us;
                if (h4m_player_->seq_obj().width > 0u && h4m_player_->seq_obj().height > 0u) {
                    w = h4m_player_->seq_obj().width;
                    h = h4m_player_->seq_obj().height;
                    frame_ptr = &h4m_player_->decoded_frame_rgba8();
                }
            } else if (h4m_frame_rgba_scratch_.size() != static_cast<size_t>(w) * static_cast<size_t>(h) * 4u) {
                h4m_frame_rgba_scratch_.assign(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u, 0u);
                for (size_t i = 3u; i < h4m_frame_rgba_scratch_.size(); i += 4u) {
                    h4m_frame_rgba_scratch_[i] = 255u;
                }
            }

            h4m_stats_.last_width  = w;
            h4m_stats_.last_height = h;
            if (frame_ptr->size() == static_cast<size_t>(w) * h * 4u) {
                ++h4m_stats_.frames_emitted;
                if (on_h4m_frame_) on_h4m_frame_(w, h, *frame_ptr, true); // DEC-022
            }
            ctx.r[3] = 0u;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "HVQM4CloseSeq") {
        return bind([this](PPCContext& ctx, Memory&) {
            h4m_stats_.close_calls += 1u;
            h4m_stats_.seq_active = false;
            if (h4m_player_ != nullptr && h4m_player_->is_open()) {
                h4m_player_->close();
            }
            ctx.r[3] = 0u;
            hle_return(ctx);
            return true;
        });
    }

    // ---- GX & MTX Subsystem ----
    // Note: Do NOT HLE-stub GXInit() — native GXInit() initializes __GXData shadow registers
    // (tevc[], teva[], tref[], genMode, cmode0, zmode) with their upper 8-bit Flipper BP IDs!
    if (name == "GXSetDrawSyncCallback") {
        return bind([this](PPCContext& ctx, Memory&) {
            const uint32_t prev = gx_draw_sync_cb_va_;
            gx_draw_sync_cb_va_ = ctx.r[3];
            ctx.r[3] = prev;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "GXSetDrawDoneCallback") {
        return bind([this](PPCContext& ctx, Memory&) {
            const uint32_t prev = gx_draw_done_cb_va_;
            gx_draw_done_cb_va_ = ctx.r[3];
            ctx.r[3] = prev;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "GXDrawDone" || name == "GXWaitDrawDone" || name == "GXSetDrawDone") {
        return bind([this, &interp](PPCContext& ctx, Memory& mem) {
            if (gx_draw_done_cb_va_ != 0u) {
                invoke_guest_callback(interp, ctx, mem, gx_draw_done_cb_va_, 0u, 0u);
            }
            ctx.r[3] = 0u;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "GXFlush" || name == "GXPixModeSync" || name == "GXInitFifoBase" || name == "GXInitFifoPtrs" ||
        name == "GXInitFifoLimits" || name == "GXSetCPUFifo" || name == "GXSetGPFifo" ||
        name == "GXSetCurrentGXThread" || name == "__GXFifoInit" || name == "__GXCleanGPFifo" ||
        name == "GXSetBreakPtCallback" || name == "GXAbortFrame") {
        return bind([](PPCContext& ctx, Memory&) { ctx.r[3] = 0u; hle_return(ctx); return true; });
    }
    if (name == "GXGetCPUFifo" || name == "GXGetGPFifo") {
        return bind([this](PPCContext& ctx, Memory&) { ctx.r[3] = gx_fifo_obj_va_; hle_return(ctx); return true; });
    }
    if (name == "GXLoadTexObj" || name == "GXLoadTexObjPreLoaded") {
        const bool is_preloaded = (name == "GXLoadTexObjPreLoaded");
        return bind([this, is_preloaded](PPCContext& ctx, Memory& mem) {
            const uint32_t obj_va = ctx.r[3];
            const uint32_t map_id = (is_preloaded ? ctx.r[5] : ctx.r[4]) & 7u;
            GxBoundTexture& slot = gx_bound_textures_[map_id];
            slot.obj_va = obj_va;
            slot.loads += 1ull;
            gx_tex_loads_ += 1ull;
            if (mem.is_valid_range(obj_va, 32u)) {
                const uint32_t mode0  = mem.read_u32(obj_va + 0x00u);
                const uint32_t image0 = mem.read_u32(obj_va + 0x08u);
                const uint32_t image3 = mem.read_u32(obj_va + 0x0Cu);
                slot.wrap_s   = static_cast<uint8_t>(mode0 & 3u);
                slot.wrap_t   = static_cast<uint8_t>((mode0 >> 2) & 3u);
                slot.width    = static_cast<uint16_t>((image0 & 0x3FFu) + 1u);
                slot.height   = static_cast<uint16_t>(((image0 >> 10) & 0x3FFu) + 1u);
                slot.format   = static_cast<uint8_t>((image0 >> 20) & 0xFu);
                slot.image_va = 0x80000000u | ((image3 & 0x00FFFFFFu) << 5);
                slot.tlut     = mem.read_u32(obj_va + 0x18u);
            }
            if (on_gx_load_tex_) {
                on_gx_load_tex_(map_id, slot);
            }
            if (gx_tex_loads_ <= 5ull) {
                ngc::global_logger().logf(
                    ngc::LogLevel::Info,
                    "HLE_GX",
                    "%s #%llu map=%u obj=0x%08X img=0x%08X %ux%u fmt=%u tlut=%u",
                    is_preloaded ? "GXLoadTexObjPreLoaded" : "GXLoadTexObj",
                    static_cast<unsigned long long>(gx_tex_loads_),
                    map_id,
                    slot.obj_va,
                    slot.image_va,
                    static_cast<unsigned>(slot.width),
                    static_cast<unsigned>(slot.height),
                    static_cast<unsigned>(slot.format),
                    slot.tlut);
            }
            hle_return(ctx);
            return true;
        });
    }
    if (name == "GXLoadTlut") {
        return bind([this](PPCContext& ctx, Memory& mem) {
            const uint32_t tlut_obj_va = ctx.r[3];
            const uint32_t tlut_name   = ctx.r[4];
            gx_tlut_objs_[tlut_name] = tlut_obj_va;
            gx_tlut_loads_ += 1ull;
            if (on_gx_load_tlut_ && mem.is_valid_range(tlut_obj_va, 12u)) {
                const uint32_t w0 = mem.read_u32(tlut_obj_va + 0x00u);
                const uint32_t w1 = mem.read_u32(tlut_obj_va + 0x04u);
                const uint16_t num_entries = mem.read_u16(tlut_obj_va + 0x08u);
                const uint32_t fmt = (w0 >> 10) & 3u;
                const uint32_t data_va = 0x80000000u | ((w1 & 0x00FFFFFFu) << 5);
                on_gx_load_tlut_(tlut_name, data_va, fmt, num_entries);
            }
            hle_return(ctx);
            return true;
        });
    }
    if (name == "GXSetTexCoordScaleManually") {
        return bind([this](PPCContext& ctx, Memory&) {
            if (on_gx_tex_coord_scale_) {
                on_gx_tex_coord_scale_(
                    ctx.r[3] & 7u,
                    ctx.r[4] != 0u,
                    static_cast<uint16_t>(ctx.r[5] & 0xFFFFu),
                    static_cast<uint16_t>(ctx.r[6] & 0xFFFFu));
            }
            hle_return(ctx);
            return true;
        });
    }
    if (name == "GXSetTexRegionCallback") {
        return bind([this](PPCContext& ctx, Memory&) {
            const uint32_t prev = gx_tex_region_cb_va_;
            gx_tex_region_cb_va_ = ctx.r[3];
            ctx.r[3] = prev;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "GXSetTlutRegionCallback") {
        return bind([this](PPCContext& ctx, Memory&) {
            const uint32_t prev = gx_tlut_region_cb_va_;
            gx_tlut_region_cb_va_ = ctx.r[3];
            ctx.r[3] = prev;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "GXSetDispCopyGamma") {
        return bind([this](PPCContext& ctx, Memory&) {
            vi_.disp_gamma = ctx.r[3];
            hle_return(ctx);
            return true;
        });
    }
    if (name == "GXSetCopyClear") {
        return bind([this](PPCContext& ctx, Memory& mem) {
            // PPC EABI passes 4-byte GXColor struct by pointer in r3 (or packed 0xRRGGBBAA)
            if (ctx.r[3] >= 0x80000000u && ctx.r[3] < 0x81800000u && mem.is_valid_range(ctx.r[3], 4u)) {
                vi_.copy_clear_rgba = mem.read_u32(ctx.r[3]);
            } else {
                vi_.copy_clear_rgba = ctx.r[3];
            }
            hle_return(ctx);
            return true;
        });
    }
    if (name == "GXCopyDisp") {
        return bind([this](PPCContext& ctx, Memory& mem) {
            gx_initialized_ = true;
            if (ctx.r[3] != 0u) vi_.xfb_vaddr = ctx.r[3];
            vi_.copy_disp_cnt += 1u;
            if (vi_.copy_disp_cnt <= 5u) {
                ngc::global_logger().logf(
                    ngc::LogLevel::Info,
                    "HLE_GX",
                    "GXCopyDisp #%u xfb=0x%08X clear=%u clear_rgba=0x%08X fifo_writes=%llu",
                    vi_.copy_disp_cnt,
                    vi_.xfb_vaddr,
                    ctx.r[4],
                    vi_.copy_clear_rgba,
                    static_cast<unsigned long long>(mem.fifo_write_count()));
            }
            if (on_gx_copy_disp_) {
                on_gx_copy_disp_(vi_, ctx.r[4] != 0u);
            }
            hle_return(ctx);
            return true;
        });
    }
    if (name == "GXSetTexCopySrc") {
        return bind([this](PPCContext& ctx, Memory&) {
            tex_copy_params_.src_x = static_cast<uint16_t>(ctx.r[3] & 0x3FFu);
            tex_copy_params_.src_y = static_cast<uint16_t>(ctx.r[4] & 0x3FFu);
            tex_copy_params_.src_w = static_cast<uint16_t>(ctx.r[5] & 0x3FFu);
            tex_copy_params_.src_h = static_cast<uint16_t>(ctx.r[6] & 0x3FFu);
            hle_return(ctx);
            return true;
        });
    }
    if (name == "GXSetTexCopyDst") {
        return bind([this](PPCContext& ctx, Memory&) {
            tex_copy_params_.dst_w   = static_cast<uint16_t>(ctx.r[3] & 0x3FFu);
            tex_copy_params_.dst_h   = static_cast<uint16_t>(ctx.r[4] & 0x3FFu);
            tex_copy_params_.dst_fmt = ctx.r[5];
            tex_copy_params_.mipmap  = (ctx.r[6] != 0u);
            hle_return(ctx);
            return true;
        });
    }
    if (name == "GXCopyTex") {
        return bind([this](PPCContext& ctx, Memory&) {
            const uint32_t dest_va = ctx.r[3];
            const bool clear       = (ctx.r[4] != 0u);
            gx_copy_tex_cnt_ += 1u;
            if (gx_copy_tex_cnt_ <= 8u) {
                ngc::global_logger().logf(
                    ngc::LogLevel::Info,
                    "HLE_GX",
                    "GXCopyTex #%u dest=0x%08X src=(%u,%u,%u,%u) dst=(%u,%u fmt=0x%X mip=%u) clear=%u",
                    gx_copy_tex_cnt_,
                    dest_va,
                    static_cast<unsigned>(tex_copy_params_.src_x),
                    static_cast<unsigned>(tex_copy_params_.src_y),
                    static_cast<unsigned>(tex_copy_params_.src_w),
                    static_cast<unsigned>(tex_copy_params_.src_h),
                    static_cast<unsigned>(tex_copy_params_.dst_w),
                    static_cast<unsigned>(tex_copy_params_.dst_h),
                    tex_copy_params_.dst_fmt,
                    tex_copy_params_.mipmap ? 1u : 0u,
                    clear ? 1u : 0u);
            }
            if (on_gx_copy_tex_) {
                on_gx_copy_tex_(dest_va, tex_copy_params_, clear);
            }
            ctx.r[3] = 0u;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "C_MTXPerspective") {
        return bind([this](PPCContext& ctx, Memory& mem) {
            const uint32_t mtx_va = ctx.r[3];
            const float fov_deg   = static_cast<float>(ctx.f[1]);
            float aspect          = static_cast<float>(ctx.f[2]);
            const float z_near    = static_cast<float>(ctx.f[3]);
            const float z_far     = static_cast<float>(ctx.f[4]);
            if (aspect_mode_ != ngc::AspectRatioMode::Original_4_3 && std::fabs(aspect - (4.0f / 3.0f)) < 0.08f) {
                aspect = ngc::resolve_target_aspect_ratio(aspect_mode_);
            }
            const float angle = fov_deg * 0.5f * (kPi / 180.0f);
            const float cot   = 1.0f / std::tan(angle);
            const float tmp   = 1.0f / (z_far - z_near);
            float m[16]{};
            m[0]  = cot / aspect;
            m[5]  = cot;
            m[10] = -z_near * tmp;
            m[11] = -(z_far * z_near) * tmp;
            m[14] = -1.0f;
            for (uint32_t i = 0; i < 16u; ++i) {
                mem.write_f32(mtx_va + i * 4u, m[i]);
            }
            hle_return(ctx);
            return true;
        });
    }
    // ---- Native C++20 HLE for hot Dolphin SDK memory & 3x4 matrix math (verified entries via vj_sdk_matches.json) ----
    if (name == "memcpy") {
        return bind([](PPCContext& ctx, Memory& mem) {
            const uint32_t dst_va = ctx.r[3];
            const uint32_t src_va = ctx.r[4];
            const uint32_t len    = ctx.r[5];
            if (len > 0u) {
                const uint32_t d_off = dst_va - kGcRamBase;
                const uint32_t s_off = src_va - kGcRamBase;
                if (d_off <= kGcRamSize && len <= kGcRamSize - d_off &&
                    s_off <= kGcRamSize && len <= kGcRamSize - s_off) {
                    std::memmove(mem.writable_ram(d_off, len), mem.execution_ram() + s_off, len);
                } else {
                    for (uint32_t i = 0u; i < len; ++i) {
                        mem.write_u8(dst_va + i, mem.read_u8(src_va + i));
                    }
                }
            }
            hle_return(ctx);
            return true;
        });
    }
    if (name == "memset") {
        return bind([](PPCContext& ctx, Memory& mem) {
            const uint32_t dst_va = ctx.r[3];
            const uint8_t  val    = static_cast<uint8_t>(ctx.r[4] & 0xFFu);
            const uint32_t len    = ctx.r[5];
            if (len > 0u) {
                const uint32_t d_off = dst_va - kGcRamBase;
                if (d_off <= kGcRamSize && len <= kGcRamSize - d_off) {
                    std::memset(mem.writable_ram(d_off, len), val, len);
                } else {
                    for (uint32_t i = 0u; i < len; ++i) {
                        mem.write_u8(dst_va + i, val);
                    }
                }
            }
            hle_return(ctx);
            return true;
        });
    }
    if (name == "PSMTXIdentity") {
        return bind([](PPCContext& ctx, Memory& mem) {
            const uint32_t va = ctx.r[3];
            static constexpr float kId[12] = {
                1.0f, 0.0f, 0.0f, 0.0f,
                0.0f, 1.0f, 0.0f, 0.0f,
                0.0f, 0.0f, 1.0f, 0.0f
            };
            for (uint32_t i = 0u; i < 12u; ++i) mem.write_f32(va + i * 4u, kId[i]);
            hle_return(ctx);
            return true;
        });
    }
    if (name == "PSMTXConcat") {
        return bind([](PPCContext& ctx, Memory& mem) {
            const uint32_t a_va = ctx.r[3];
            const uint32_t b_va = ctx.r[4];
            const uint32_t o_va = ctx.r[5];
            float a[12], b[12], o[12];
            for (uint32_t i = 0u; i < 12u; ++i) {
                a[i] = mem.read_f32(a_va + i * 4u);
                b[i] = mem.read_f32(b_va + i * 4u);
            }
            for (uint32_t r = 0u; r < 3u; ++r) {
                const float a0 = a[r * 4u + 0u], a1 = a[r * 4u + 1u], a2 = a[r * 4u + 2u], a3 = a[r * 4u + 3u];
                o[r * 4u + 0u] = a0 * b[0] + a1 * b[4] + a2 * b[8];
                o[r * 4u + 1u] = a0 * b[1] + a1 * b[5] + a2 * b[9];
                o[r * 4u + 2u] = a0 * b[2] + a1 * b[6] + a2 * b[10];
                o[r * 4u + 3u] = a0 * b[3] + a1 * b[7] + a2 * b[11] + a3;
            }
            for (uint32_t i = 0u; i < 12u; ++i) mem.write_f32(o_va + i * 4u, o[i]);
            hle_return(ctx);
            return true;
        });
    }
    if (name == "PSMTXTranspose") {
        return bind([](PPCContext& ctx, Memory& mem) {
            const uint32_t s_va = ctx.r[3];
            const uint32_t d_va = ctx.r[4];
            float s[12];
            for (uint32_t i = 0u; i < 12u; ++i) s[i] = mem.read_f32(s_va + i * 4u);
            const float d[12] = {
                s[0], s[4], s[8],  0.0f,
                s[1], s[5], s[9],  0.0f,
                s[2], s[6], s[10], 0.0f
            };
            for (uint32_t i = 0u; i < 12u; ++i) mem.write_f32(d_va + i * 4u, d[i]);
            hle_return(ctx);
            return true;
        });
    }
    if (name == "PSMTXInverse") {
        return bind([](PPCContext& ctx, Memory& mem) {
            const uint32_t s_va = ctx.r[3];
            const uint32_t d_va = ctx.r[4];
            float m[12];
            for (uint32_t i = 0u; i < 12u; ++i) m[i] = mem.read_f32(s_va + i * 4u);
            const float det = m[0] * (m[5] * m[10] - m[6] * m[9])
                            - m[1] * (m[4] * m[10] - m[6] * m[8])
                            + m[2] * (m[4] * m[9]  - m[5] * m[8]);
            if (det == 0.0f) {
                ctx.r[3] = 0u;
                hle_return(ctx);
                return true;
            }
            const float inv = 1.0f / det;
            float o[12];
            o[0]  =  (m[5] * m[10] - m[6] * m[9]) * inv;
            o[1]  = -(m[1] * m[10] - m[2] * m[9]) * inv;
            o[2]  =  (m[1] * m[6]  - m[2] * m[5]) * inv;
            o[4]  = -(m[4] * m[10] - m[6] * m[8]) * inv;
            o[5]  =  (m[0] * m[10] - m[2] * m[8]) * inv;
            o[6]  = -(m[0] * m[6]  - m[2] * m[4]) * inv;
            o[8]  =  (m[4] * m[9]  - m[5] * m[8]) * inv;
            o[9]  = -(m[0] * m[9]  - m[1] * m[8]) * inv;
            o[10] =  (m[0] * m[5]  - m[1] * m[4]) * inv;
            o[3]  = -(o[0] * m[3] + o[1] * m[7] + o[2]  * m[11]);
            o[7]  = -(o[4] * m[3] + o[5] * m[7] + o[6]  * m[11]);
            o[11] = -(o[8] * m[3] + o[9] * m[7] + o[10] * m[11]);
            for (uint32_t i = 0u; i < 12u; ++i) mem.write_f32(d_va + i * 4u, o[i]);
            ctx.r[3] = 1u;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "PSMTXRotTrig") {
        return bind([](PPCContext& ctx, Memory& mem) {
            const uint32_t va   = ctx.r[3];
            const char     axis = static_cast<char>(ctx.r[4] & 0xFFu);
            const float    s    = static_cast<float>(ctx.f[1]);
            const float    c    = static_cast<float>(ctx.f[2]);
            float m[12]{};
            if (axis == 'x' || axis == 'X') {
                m[0] = 1.0f; m[5] = c; m[6] = -s; m[9] = s; m[10] = c;
            } else if (axis == 'y' || axis == 'Y') {
                m[0] = c; m[2] = s; m[5] = 1.0f; m[8] = -s; m[10] = c;
            } else {
                m[0] = c; m[1] = -s; m[4] = s; m[5] = c; m[10] = 1.0f;
            }
            for (uint32_t i = 0u; i < 12u; ++i) mem.write_f32(va + i * 4u, m[i]);
            hle_return(ctx);
            return true;
        });
    }
    if (name == "PSMTXTrans") {
        return bind([](PPCContext& ctx, Memory& mem) {
            const uint32_t va = ctx.r[3];
            const float m[12] = {
                1.0f, 0.0f, 0.0f, static_cast<float>(ctx.f[1]),
                0.0f, 1.0f, 0.0f, static_cast<float>(ctx.f[2]),
                0.0f, 0.0f, 1.0f, static_cast<float>(ctx.f[3])
            };
            for (uint32_t i = 0u; i < 12u; ++i) mem.write_f32(va + i * 4u, m[i]);
            hle_return(ctx);
            return true;
        });
    }
    if (name == "PSMTXScale") {
        return bind([](PPCContext& ctx, Memory& mem) {
            const uint32_t va = ctx.r[3];
            const float m[12] = {
                static_cast<float>(ctx.f[1]), 0.0f, 0.0f, 0.0f,
                0.0f, static_cast<float>(ctx.f[2]), 0.0f, 0.0f,
                0.0f, 0.0f, static_cast<float>(ctx.f[3]), 0.0f
            };
            for (uint32_t i = 0u; i < 12u; ++i) mem.write_f32(va + i * 4u, m[i]);
            hle_return(ctx);
            return true;
        });
    }
    if (name == "PSMTXMultVec") {
        return bind([](PPCContext& ctx, Memory& mem) {
            const uint32_t m_va = ctx.r[3];
            const uint32_t s_va = ctx.r[4];
            const uint32_t d_va = ctx.r[5];
            const float vx = mem.read_f32(s_va + 0u);
            const float vy = mem.read_f32(s_va + 4u);
            const float vz = mem.read_f32(s_va + 8u);
            const float ox = mem.read_f32(m_va + 0u)  * vx + mem.read_f32(m_va + 4u)  * vy + mem.read_f32(m_va + 8u)  * vz + mem.read_f32(m_va + 12u);
            const float oy = mem.read_f32(m_va + 16u) * vx + mem.read_f32(m_va + 20u) * vy + mem.read_f32(m_va + 24u) * vz + mem.read_f32(m_va + 28u);
            const float oz = mem.read_f32(m_va + 32u) * vx + mem.read_f32(m_va + 36u) * vy + mem.read_f32(m_va + 40u) * vz + mem.read_f32(m_va + 44u);
            mem.write_f32(d_va + 0u, ox);
            mem.write_f32(d_va + 4u, oy);
            mem.write_f32(d_va + 8u, oz);
            hle_return(ctx);
            return true;
        });
    }
    if (name == "PSMTXMultVecSR") {
        return bind([](PPCContext& ctx, Memory& mem) {
            const uint32_t m_va = ctx.r[3];
            const uint32_t s_va = ctx.r[4];
            const uint32_t d_va = ctx.r[5];
            const float vx = mem.read_f32(s_va + 0u);
            const float vy = mem.read_f32(s_va + 4u);
            const float vz = mem.read_f32(s_va + 8u);
            const float ox = mem.read_f32(m_va + 0u)  * vx + mem.read_f32(m_va + 4u)  * vy + mem.read_f32(m_va + 8u)  * vz;
            const float oy = mem.read_f32(m_va + 16u) * vx + mem.read_f32(m_va + 20u) * vy + mem.read_f32(m_va + 24u) * vz;
            const float oz = mem.read_f32(m_va + 32u) * vx + mem.read_f32(m_va + 36u) * vy + mem.read_f32(m_va + 40u) * vz;
            mem.write_f32(d_va + 0u, ox);
            mem.write_f32(d_va + 4u, oy);
            mem.write_f32(d_va + 8u, oz);
            hle_return(ctx);
            return true;
        });
    }
    if (name == "C_MTXOrtho") {
        return bind([](PPCContext& ctx, Memory& mem) {
            const uint32_t mtx_va = ctx.r[3];
            const float t = static_cast<float>(ctx.f[1]);
            const float b = static_cast<float>(ctx.f[2]);
            const float l = static_cast<float>(ctx.f[3]);
            const float r = static_cast<float>(ctx.f[4]);
            const float n = static_cast<float>(ctx.f[5]);
            const float f = static_cast<float>(ctx.f[6]);
            float m[16]{};
            m[0]  =  2.0f / (r - l);
            m[3]  = -(r + l) / (r - l);
            m[5]  =  2.0f / (t - b);
            m[7]  = -(t + b) / (t - b);
            m[10] = -1.0f / (f - n);
            m[11] = -f / (f - n);
            m[15] =  1.0f;
            for (uint32_t i = 0; i < 16u; ++i) {
                mem.write_f32(mtx_va + i * 4u, m[i]);
            }
            hle_return(ctx);
            return true;
        });
    }

    // ---- Audio AX / AI / AR / ARQ / DSP Subsystem ----
    if (name == "AIStopDMA") {
        return bind([this](PPCContext& ctx, Memory&) { audio_.on_ai_stop_dma(); ai_irq_pending_ = false; hle_return(ctx); return true; });
    }
    if (name == "AIGetDMABytesLeft" || name == "AIGetDMAEnableFlag" ||
        name == "AIGetDMAStartAddr" || name == "AIGetDMALength") {
        return bind([this, name](PPCContext& ctx, Memory&) {
            if (name == "AIGetDMABytesLeft") ctx.r[3] = audio_.ai_dma_bytes_left();
            else if (name == "AIGetDMAEnableFlag") ctx.r[3] = audio_.stats().ai_dma_started;
            else if (name == "AIGetDMAStartAddr") ctx.r[3] = audio_.stats().ai_dma_addr;
            else ctx.r[3] = audio_.stats().ai_dma_len;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "AIReset" || name == "AIInit") {
        return bind([this](PPCContext& ctx, Memory&) { audio_.on_ai_init(); ai_irq_pending_ = false; hle_return(ctx); return true; });
    }
    if (name == "AIInitDMA") {
        return bind([this](PPCContext& ctx, Memory&) {
            audio_.on_ai_init_dma(ctx.r[3], ctx.r[4]);
            hle_return(ctx);
            return true;
        });
    }
    if (name == "AIStartDMA") {
        return bind([this](PPCContext& ctx, Memory&) { audio_.on_ai_start_dma(); hle_return(ctx); return true; });
    }
    if (name == "AIRegisterDMACallback") {
        return bind([this](PPCContext& ctx, Memory&) {
            const uint32_t prev = ai_dma_cb_va_;
            if (!ctx.r[3] || (prev && prev != ctx.r[3])) {
                audio_.discard_dma_buffers();
                ai_irq_pending_ = false;
            }
            ai_dma_cb_va_ = ctx.r[3];
            ctx.r[3] = prev;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "AISetDSPSampleRate") {
        return bind([this](PPCContext& ctx, Memory&) {
            ai_dsp_sample_rate_ = ctx.r[3] & 1u;
            audio_.set_output_sample_rate(ai_dsp_sample_rate_hz());
            ctx.r[3] = 0u;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "AIGetDSPSampleRate") {
        return bind([this](PPCContext& ctx, Memory&) {
            ctx.r[3] = ai_dsp_sample_rate_;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "ARInit") {
        return bind([this](PPCContext& ctx, Memory&) {
            audio_.on_ar_init();
            ctx.r[3] = 0x00004000u; // ARAM user base
            hle_return(ctx);
            return true;
        });
    }
    if (name == "ARStartDMA") {
        return bind([this](PPCContext& ctx, Memory& mem) {
            audio_.on_aram_transfer(mem, ctx.r[3], ctx.r[4], ctx.r[5], ctx.r[6]);
            hle_return(ctx);
            return true;
        });
    }
    if (name == "ARRegisterDMACallback" || name == "ARQInit" || name == "ARQFlushQueue") {
        return bind([](PPCContext& ctx, Memory&) { ctx.r[3] = 0u; hle_return(ctx); return true; });
    }
    if (name == "ARQPostRequest") {
        return bind([this](PPCContext& ctx, Memory& mem) {
            // ARQPostRequest(req(r3), owner(r4), type(r5), prio(r6), src(r7), dst(r8), len(r9), cb(r10))
            // Defer callback via pending_dvd_callbacks_ so guest post-call busy flags (e.g. b156=1)
            // are written BEFORE the completion callback clears them, matching real Dolphin ARQ IRQ timing.
            const uint32_t req_va = ctx.r[3];
            const uint32_t type   = ctx.r[5];
            const uint32_t src    = ctx.r[7];
            const uint32_t dst    = ctx.r[8];
            const uint32_t len    = ctx.r[9];
            const uint32_t cb_va  = ctx.r[10];
            if (type == 0u) {
                audio_.on_aram_transfer(mem, 0u, src, dst, len);
            } else {
                audio_.on_aram_transfer(mem, 1u, dst, src, len);
            }
            if (cb_va != 0u) {
                pending_dvd_callbacks_.push_back({cb_va, req_va, 0u});
            }
            hle_return(ctx);
            return true;
        });
    }
    if (name == "AXInit") {
        return bind([this](PPCContext& ctx, Memory&) {
            if (ai_dma_cb_va_ != 0u && !audio_.stats().ax_initialized) {
                audio_.discard_dma_buffers();
                ai_dma_cb_va_ = 0;
                ai_irq_pending_ = false;
            }
            audio_.on_ax_init();
            ngc::global_logger().log(ngc::LogLevel::Info, "HLE_AX", "AXInit() completed");
            hle_return(ctx);
            return true;
        });
    }
    if (name == "AXSetMode") {
        return bind([](PPCContext& ctx, Memory&) { hle_return(ctx); return true; });
    }
    if (name == "AXRegisterCallback") {
        return bind([this](PPCContext& ctx, Memory&) {
            const uint32_t prev = ax_user_cb_va_;
            ax_user_cb_va_ = ctx.r[3];
            ctx.r[3] = prev;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "AXAcquireVoice") {
        return bind([this](PPCContext& ctx, Memory& mem) {
            uint32_t vpb = 0u;
            size_t picked_idx = ax_vpb_used_.size();
            for (size_t i = 0u; i < ax_vpb_used_.size(); ++i) {
                if (!ax_vpb_used_[i]) {
                    ax_vpb_used_[i] = true;
                    picked_idx = i;
                    vpb = 0x817D0000u + static_cast<uint32_t>(i) * 0x240u;
                    break;
                }
            }
            const uint32_t acquired = (vpb != 0u) ? audio_.acquire_voice(ctx.r[3], vpb) : 0u;
            if (acquired == 0u && picked_idx < ax_vpb_used_.size()) {
                ax_vpb_used_[picked_idx] = false;
            } else if (acquired != 0u && mem.is_valid_range(acquired, 0x240u)) {
                mem.zero_range(acquired, 0x240u);
                mem.write_u32(acquired + 0x14u, ctx.r[3]); // priority
                mem.write_u32(acquired + 0x18u, ctx.r[5]); // callback
            }
            ctx.r[3] = acquired;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "AXFreeVoice") {
        return bind([this](PPCContext& ctx, Memory& mem) {
            const uint32_t vpb = ctx.r[3];
            if (vpb >= 0x817D0000u && ((vpb - 0x817D0000u) % 0x240u) == 0u) {
                const uint32_t slot = (vpb - 0x817D0000u) / 0x240u;
                if (slot < ax_vpb_used_.size()) {
                    ax_vpb_used_[slot] = false;
                }
            }
            if (vpb != 0u && mem.is_valid_range(vpb, 0x240u)) {
                mem.write_u16(vpb + 0x146u, 0u);
                mem.write_u32(vpb + 0x20u, 1u);
            }
            audio_.free_voice(vpb);
            hle_return(ctx);
            return true;
        });
    }
    if (name == "AXSetVoiceState") {
        return bind([this](PPCContext& ctx, Memory& mem) {
            const uint32_t vpb = ctx.r[3];
            const uint16_t st  = static_cast<uint16_t>(ctx.r[4] & 0xFFFFu);
            audio_.set_voice_state(vpb, st);
            if (vpb != 0u && mem.is_valid_range(vpb, 0x240u)) {
                mem.write_u16(vpb + 0x146u, st);
                mem.write_u32(vpb + 0x1Cu, mem.read_u32(vpb + 0x1Cu) | 0x00000004u);
                if (st == 0u) {
                    mem.write_u32(vpb + 0x20u, 1u);
                }
            }
            hle_return(ctx);
            return true;
        });
    }
    if (name == "AXSetVoiceAddr") {
        return bind([this](PPCContext& ctx, Memory& mem) {
            const uint32_t vpb     = ctx.r[3];
            const uint32_t addr_va = ctx.r[4];
            audio_.set_voice_addr(vpb, mem, addr_va);
            if (vpb != 0u && addr_va != 0u &&
                mem.is_valid_range(vpb, 0x240u) && mem.is_valid_range(addr_va, 16u)) {
                for (uint32_t off = 0u; off < 16u; off += 4u) {
                    mem.write_u32(vpb + 0x1A6u + off, mem.read_u32(addr_va + off));
                }
                const uint32_t sync = (mem.read_u32(vpb + 0x1Cu) & ~0x0000E000u) | 0x00021000u;
                mem.write_u32(vpb + 0x1Cu, sync);
            }
            hle_return(ctx);
            return true;
        });
    }
    if (name == "AXSetVoiceLoop") {
        return bind([this](PPCContext& ctx, Memory& mem) {
            const uint32_t vpb = ctx.r[3];
            const uint16_t lf  = static_cast<uint16_t>(ctx.r[4] & 0xFFFFu);
            audio_.set_voice_loop(vpb, lf);
            if (vpb != 0u && mem.is_valid_range(vpb, 0x240u)) {
                mem.write_u16(vpb + 0x1A6u, lf);
                mem.write_u32(vpb + 0x1Cu, mem.read_u32(vpb + 0x1Cu) | 0x00002000u);
            }
            hle_return(ctx);
            return true;
        });
    }
    if (name == "AXSetVoiceLoopAddr") {
        return bind([this](PPCContext& ctx, Memory& mem) {
            const uint32_t vpb = ctx.r[3];
            audio_.set_voice_loop_addr(vpb, ctx.r[4]);
            if (vpb != 0u && mem.is_valid_range(vpb, 0x240u)) {
                mem.write_u32(vpb + 0x1AAu, ctx.r[4]);
                mem.write_u32(vpb + 0x1Cu, mem.read_u32(vpb + 0x1Cu) | 0x00004000u);
            }
            hle_return(ctx);
            return true;
        });
    }
    if (name == "AXSetVoiceEndAddr") {
        return bind([this](PPCContext& ctx, Memory& mem) {
            const uint32_t vpb = ctx.r[3];
            audio_.set_voice_end_addr(vpb, ctx.r[4]);
            if (vpb != 0u && mem.is_valid_range(vpb, 0x240u)) {
                mem.write_u32(vpb + 0x1AEu, ctx.r[4]);
                mem.write_u32(vpb + 0x1Cu, mem.read_u32(vpb + 0x1Cu) | 0x00008000u);
            }
            hle_return(ctx);
            return true;
        });
    }
    if (name == "AXSetVoiceAdpcm") {
        return bind([this](PPCContext& ctx, Memory& mem) {
            const uint32_t vpb = ctx.r[3];
            const uint32_t adp = ctx.r[4];
            audio_.set_voice_adpcm(vpb, mem, adp);
            if (vpb != 0u && adp != 0u &&
                mem.is_valid_range(vpb, 0x240u) && mem.is_valid_range(adp, 40u)) {
                for (uint32_t off = 0u; off < 40u; off += 4u) {
                    mem.write_u32(vpb + 0x1B6u + off, mem.read_u32(adp + off));
                }
                mem.write_u32(vpb + 0x1Cu, mem.read_u32(vpb + 0x1Cu) | 0x00020000u);
            }
            hle_return(ctx);
            return true;
        });
    }
    if (name == "AXSetVoiceAdpcmLoop") {
        return bind([this](PPCContext& ctx, Memory& mem) {
            const uint32_t vpb = ctx.r[3];
            const uint32_t lp  = ctx.r[4];
            audio_.set_voice_adpcm_loop(vpb, mem, lp);
            if (vpb != 0u && lp != 0u &&
                mem.is_valid_range(vpb, 0x240u) && mem.is_valid_range(lp, 6u)) {
                for (uint32_t off = 0u; off < 6u; off += 2u) {
                    mem.write_u16(vpb + 0x1ECu + off, mem.read_u16(lp + off));
                }
                mem.write_u32(vpb + 0x1Cu, mem.read_u32(vpb + 0x1Cu) | 0x00080000u);
            }
            hle_return(ctx);
            return true;
        });
    }
    if (name == "AXSetVoiceSrcRatio") {
        return bind([this](PPCContext& ctx, Memory&) {
            audio_.set_voice_src_ratio(ctx.r[3], static_cast<float>(ctx.f[1]));
            hle_return(ctx);
            return true;
        });
    }
    if (name == "DSPInit" || name == "DSPSendMailToDSP" || name == "DSPCheckMailToDSP" || name == "DSPReadMailFromDSP") {
        return bind([](PPCContext& ctx, Memory&) { ctx.r[3] = 0u; hle_return(ctx); return true; });
    }
    if (name == "DSPCheckMailFromDSP" || name == "DSPCheckInit") {
        return bind([](PPCContext& ctx, Memory&) { ctx.r[3] = 1u; hle_return(ctx); return true; });
    }
    if (name == "DSPAddTask" || name == "DSPAssertTask") {
        return bind([](PPCContext& ctx, Memory&) { hle_return(ctx); return true; }); // returns r3 (task*)
    }

    // ---- EXI / SI / CARD (safe non-blocking boot handlers) ----
    if (name == "EXIInit" || name == "SIInit" || name == "CARDInit" ||
        name == "EXIClearInterrupts" || name == "EXISetExiCallback" ||
        name == "InitializeUART" || name == "WriteUARTN" ||
        name == "SIEnablePolling" || name == "SIDisablePolling" ||
        name == "SIEnablePollingInterrupt" || name == "SIRegisterPollingHandler" ||
        name == "SIUnregisterPollingHandler" || name == "SISetSamplingRate" ||
        name == "SIRefreshSamplingRate" || name == "SITransferCommands") {
        return bind([](PPCContext& ctx, Memory&) { ctx.r[3] = 0u; hle_return(ctx); return true; });
    }
    if (name == "EXILock" || name == "EXIUnlock" || name == "EXISelect" || name == "EXIDeselect" ||
        name == "EXIImm" || name == "EXIImmEx" || name == "EXIDma" || name == "EXISync" ||
        name == "EXIProbe" || name == "__EXIProbe" || name == "EXIAttach" || name == "EXIDetach" ||
        name == "__SITransfer") {
        return bind([](PPCContext& ctx, Memory&) { ctx.r[3] = 1u; hle_return(ctx); return true; });
    }
    if (name == "EXIGetState" || name == "EXIGetID" || name == "EXIProbeEx" ||
        name == "ProbeBarnacle" || name == "__OSEnableBarnacle" ||
        name == "SIGetStatus" || name == "SIGetResponse" || name == "SIGetResponseRaw") {
        return bind([](PPCContext& ctx, Memory&) { ctx.r[3] = 0u; hle_return(ctx); return true; });
    }
    if (name == "SIGetType") {
        return bind([](PPCContext& ctx, Memory&) {
            // Standard GameCube controller present on port 0 (SI_GC_STANDARD = 0x09000000)
            ctx.r[3] = (ctx.r[3] == 0u) ? 0x09000000u : 0x00000000u;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "SIGetTypeAsync") {
        return bind([this](PPCContext& ctx, Memory&) {
            const uint32_t chan  = ctx.r[3];
            const uint32_t cb_va = ctx.r[4];
            const uint32_t dev_type = (chan == 0u) ? 0x09000000u : 0x00000000u;
            if (cb_va != 0u) {
                pending_dvd_callbacks_.push_back({cb_va, chan, dev_type});
            }
            ctx.r[3] = dev_type;
            hle_return(ctx);
            return true;
        });
    }
    if (name == "CARDProbeEx") {
        return bind([this](PPCContext& ctx, Memory& mem) {
            const int32_t chan = static_cast<int32_t>(ctx.r[3]);
            const uint32_t mem_sz_va = ctx.r[4];
            const uint32_t sec_sz_va = ctx.r[5];
            if (chan == 0 && card_ensure_image(0, true)) {
                const auto& slot = card_slots_[0];
                if (mem_sz_va != 0u && mem.is_valid_range(mem_sz_va, 4u)) {
                    const uint32_t mbits = (slot.total_blocks >= kCard251TotalBlocks) ? 16u : 4u;
                    mem.write_u32(mem_sz_va, mbits);
                }
                if (sec_sz_va != 0u && mem.is_valid_range(sec_sz_va, 4u)) {
                    mem.write_u32(sec_sz_va, slot.sector_size);
                }
                card_slots_[0].last_result = 0; // CARD_RESULT_READY
                ctx.r[3] = 0u;
            } else {
                ctx.r[3] = static_cast<uint32_t>(-3); // CARD_RESULT_NOCARD
            }
            hle_return(ctx);
            return true;
        });
    }
    if (name == "CARDMountAsync") {
        return bind([this](PPCContext& ctx, Memory&) {
            const int32_t chan   = static_cast<int32_t>(ctx.r[3]);
            const uint32_t cb_va = ctx.r[6];
            int32_t rc = -3;
            if (chan == 0 && card_ensure_image(0, true)) {
                card_slots_[0].mounted = true;
                rc = 0;
                card_slots_[0].last_result = rc;
            }
            if (cb_va != 0u) {
                pending_dvd_callbacks_.push_back({cb_va, static_cast<uint32_t>(chan), static_cast<uint32_t>(rc)});
            }
            ctx.r[3] = static_cast<uint32_t>(rc);
            hle_return(ctx);
            return true;
        });
    }
    if (name == "CARDUnmount") {
        return bind([this](PPCContext& ctx, Memory&) {
            const int32_t chan = static_cast<int32_t>(ctx.r[3]);
            if (chan == 0 && card_slots_[0].mounted) {
                card_flush_image(0);
                card_slots_[0].mounted = false;
                card_slots_[0].last_result = 0;
                ctx.r[3] = 0u;
            } else {
                ctx.r[3] = static_cast<uint32_t>(-3);
            }
            hle_return(ctx);
            return true;
        });
    }
    if (name == "CARDGetResultCode" || name == "__CARDSync") {
        return bind([this](PPCContext& ctx, Memory&) {
            const int32_t chan = static_cast<int32_t>(ctx.r[3]);
            const int32_t rc = (chan >= 0 && chan < 2) ? card_slots_[static_cast<size_t>(chan)].last_result : -3;
            ctx.r[3] = static_cast<uint32_t>(rc);
            hle_return(ctx);
            return true;
        });
    }
    if (name == "CARDCheck" || name == "CARDCheckExAsync") {
        const bool is_async = (name == "CARDCheckExAsync");
        return bind([this, is_async](PPCContext& ctx, Memory& mem) {
            const int32_t chan = static_cast<int32_t>(ctx.r[3]);
            int32_t rc = -3;
            if (chan == 0 && card_slots_[0].mounted && card_slots_[0].formatted) {
                rc = 0;
                card_slots_[0].last_result = 0;
                if (is_async && ctx.r[4] != 0u && mem.is_valid_range(ctx.r[4], 4u)) {
                    mem.write_u32(ctx.r[4], 1u);
                }
            }
            if (is_async && ctx.r[5] != 0u) {
                pending_dvd_callbacks_.push_back({ctx.r[5], static_cast<uint32_t>(chan), static_cast<uint32_t>(rc)});
            }
            ctx.r[3] = static_cast<uint32_t>(rc);
            hle_return(ctx);
            return true;
        });
    }
    if (name == "CARDFormatAsync") {
        return bind([this](PPCContext& ctx, Memory&) {
            const int32_t chan = static_cast<int32_t>(ctx.r[3]);
            const uint32_t cb_va = ctx.r[4];
            int32_t rc = -3;
            if (chan == 0) {
                card_slots_[0].raw_image.clear();
                if (card_ensure_image(0, true)) {
                    card_slots_[0].mounted = true;
                    card_slots_[0].last_result = 0;
                    rc = 0;
                }
            }
            if (cb_va != 0u) {
                pending_dvd_callbacks_.push_back({cb_va, static_cast<uint32_t>(chan), static_cast<uint32_t>(rc)});
            }
            ctx.r[3] = static_cast<uint32_t>(rc);
            hle_return(ctx);
            return true;
        });
    }
    if (name == "CARDGetSectorSize") {
        return bind([this](PPCContext& ctx, Memory& mem) {
            const int32_t chan = static_cast<int32_t>(ctx.r[3]);
            const uint32_t out_va = ctx.r[4];
            if (chan == 0 && card_slots_[0].mounted && out_va != 0u && mem.is_valid_range(out_va, 4u)) {
                mem.write_u32(out_va, card_slots_[0].sector_size);
                ctx.r[3] = 0u;
            } else {
                ctx.r[3] = static_cast<uint32_t>(-3);
            }
            hle_return(ctx);
            return true;
        });
    }
    if (name == "CARDFreeBlocks") {
        return bind([this](PPCContext& ctx, Memory& mem) {
            const int32_t chan = static_cast<int32_t>(ctx.r[3]);
            const uint32_t bytes_va = ctx.r[4];
            const uint32_t files_va = ctx.r[5];
            if (chan == 0 && card_slots_[0].mounted) {
                const uint16_t free_blks = card_free_blocks_count(0);
                if (bytes_va != 0u && mem.is_valid_range(bytes_va, 4u)) {
                    mem.write_u32(bytes_va, static_cast<uint32_t>(free_blks) * card_slots_[0].sector_size);
                }
                if (files_va != 0u && mem.is_valid_range(files_va, 4u)) {
                    mem.write_u32(files_va, 127u);
                }
                card_slots_[0].last_result = 0;
                ctx.r[3] = 0u;
            } else {
                ctx.r[3] = static_cast<uint32_t>(-3);
            }
            hle_return(ctx);
            return true;
        });
    }
    if (name == "CARDOpen") {
        return bind([this](PPCContext& ctx, Memory& mem) {
            const int32_t chan = static_cast<int32_t>(ctx.r[3]);
            const std::string fname = mem.read_cstring(ctx.r[4], 32u);
            const uint32_t info_va = ctx.r[5];
            int32_t rc = -3;
            if (chan == 0 && card_slots_[0].mounted) {
                const int32_t fno = card_find_file_entry(0, fname);
                if (fno >= 0) {
                    if (info_va != 0u && mem.is_valid_range(info_va, 0x14u)) {
                        mem.write_u32(info_va + 0x00u, 0u);
                        mem.write_u32(info_va + 0x04u, static_cast<uint32_t>(fno));
                        mem.write_u32(info_va + 0x08u, 0u);
                    }
                    rc = 0;
                } else {
                    rc = -4; // CARD_RESULT_NOFILE
                }
                card_slots_[0].last_result = rc;
            }
            ctx.r[3] = static_cast<uint32_t>(rc);
            hle_return(ctx);
            return true;
        });
    }
    if (name == "CARDClose") {
        return bind([this](PPCContext& ctx, Memory& mem) {
            const uint32_t info_va = ctx.r[3];
            int32_t chan = 0;
            if (info_va != 0u && mem.is_valid_range(info_va, 8u)) {
                chan = static_cast<int32_t>(mem.read_u32(info_va + 0x00u));
            }
            if (chan == 0 && card_slots_[0].mounted) {
                card_flush_image(0);
                card_slots_[0].last_result = 0;
                ctx.r[3] = 0u;
            } else {
                ctx.r[3] = static_cast<uint32_t>(-3);
            }
            hle_return(ctx);
            return true;
        });
    }
    if (name == "CARDCreateAsync") {
        return bind([this](PPCContext& ctx, Memory& mem) {
            // CARDCreateAsync(chan(r3), fileName(r4), size(r5), fileInfo(r6), callback(r7))
            const int32_t chan = static_cast<int32_t>(ctx.r[3]);
            const std::string fname = mem.read_cstring(ctx.r[4], 32u);
            const uint32_t byte_size = ctx.r[5];
            const uint32_t info_va   = ctx.r[6];
            const uint32_t cb_va     = ctx.r[7];
            int32_t fno = -1;
            int32_t rc = card_create_file(chan, fname, byte_size, fno);
            if (rc == 0 && info_va != 0u && mem.is_valid_range(info_va, 0x14u)) {
                mem.write_u32(info_va + 0x00u, static_cast<uint32_t>(chan));
                mem.write_u32(info_va + 0x04u, static_cast<uint32_t>(fno));
                mem.write_u32(info_va + 0x08u, 0u);
            }
            if (chan >= 0 && chan < 2) card_slots_[static_cast<size_t>(chan)].last_result = rc;
            if (cb_va != 0u) {
                pending_dvd_callbacks_.push_back({cb_va, static_cast<uint32_t>(chan), static_cast<uint32_t>(rc)});
            }
            ctx.r[3] = static_cast<uint32_t>(rc);
            hle_return(ctx);
            return true;
        });
    }
    if (name == "CARDReadAsync") {
        return bind([this](PPCContext& ctx, Memory& mem) {
            // CARDReadAsync(fileInfo(r3), addr(r4), length(r5), offset(r6), callback(r7))
            const uint32_t info_va = ctx.r[3];
            const uint32_t dst_va  = ctx.r[4];
            const uint32_t length  = ctx.r[5];
            const uint32_t offset  = ctx.r[6];
            const uint32_t cb_va   = ctx.r[7];
            int32_t chan = 0;
            int32_t fno  = -1;
            if (info_va != 0u && mem.is_valid_range(info_va, 8u)) {
                chan = static_cast<int32_t>(mem.read_u32(info_va + 0x00u));
                fno  = static_cast<int32_t>(mem.read_u32(info_va + 0x04u));
            }
            const int32_t rc = card_read_file(chan, fno, mem, dst_va, length, offset);
            if (chan >= 0 && chan < 2) card_slots_[static_cast<size_t>(chan)].last_result = rc;
            if (cb_va != 0u) {
                pending_dvd_callbacks_.push_back({cb_va, static_cast<uint32_t>(chan), static_cast<uint32_t>(rc)});
            }
            ctx.r[3] = static_cast<uint32_t>(rc);
            hle_return(ctx);
            return true;
        });
    }
    if (name == "CARDWriteAsync") {
        return bind([this](PPCContext& ctx, Memory& mem) {
            // CARDWriteAsync(fileInfo(r3), addr(r4), length(r5), offset(r6), callback(r7))
            const uint32_t info_va = ctx.r[3];
            const uint32_t src_va  = ctx.r[4];
            const uint32_t length  = ctx.r[5];
            const uint32_t offset  = ctx.r[6];
            const uint32_t cb_va   = ctx.r[7];
            int32_t chan = 0;
            int32_t fno  = -1;
            if (info_va != 0u && mem.is_valid_range(info_va, 8u)) {
                chan = static_cast<int32_t>(mem.read_u32(info_va + 0x00u));
                fno  = static_cast<int32_t>(mem.read_u32(info_va + 0x04u));
            }
            const int32_t rc = card_write_file(chan, fno, mem, src_va, length, offset);
            if (chan >= 0 && chan < 2) card_slots_[static_cast<size_t>(chan)].last_result = rc;
            if (cb_va != 0u) {
                pending_dvd_callbacks_.push_back({cb_va, static_cast<uint32_t>(chan), static_cast<uint32_t>(rc)});
            }
            ctx.r[3] = static_cast<uint32_t>(rc);
            hle_return(ctx);
            return true;
        });
    }
    if (name == "CARDDeleteAsync") {
        return bind([this](PPCContext& ctx, Memory& mem) {
            const int32_t chan = static_cast<int32_t>(ctx.r[3]);
            const std::string fname = mem.read_cstring(ctx.r[4], 32u);
            const uint32_t cb_va = ctx.r[5];
            const int32_t rc = card_delete_file(chan, fname);
            if (chan >= 0 && chan < 2) card_slots_[static_cast<size_t>(chan)].last_result = rc;
            if (cb_va != 0u) {
                pending_dvd_callbacks_.push_back({cb_va, static_cast<uint32_t>(chan), static_cast<uint32_t>(rc)});
            }
            ctx.r[3] = static_cast<uint32_t>(rc);
            hle_return(ctx);
            return true;
        });
    }
    if (name == "CARDGetStatus") {
        return bind([this](PPCContext& ctx, Memory& mem) {
            const int32_t chan = static_cast<int32_t>(ctx.r[3]);
            const int32_t fno  = static_cast<int32_t>(ctx.r[4]);
            const uint32_t stat_va = ctx.r[5];
            int32_t rc = -3;
            if (chan == 0 && card_slots_[0].mounted) {
                const int32_t ent = card_find_by_fileno(0, fno);
                if (ent >= 0 && stat_va != 0u && mem.is_valid_range(stat_va, 0x6Cu)) {
                    const size_t dir_off = static_cast<size_t>(kCardSectorSize) + static_cast<size_t>(ent) * 64u;
                    const uint8_t* d = card_slots_[0].raw_image.data() + dir_off;
                    mem.zero_range(stat_va, 0x6Cu);
                    for (uint32_t k = 0u; k < 32u; ++k) mem.write_u8(stat_va + k, d[0x08u + k]);
                    const uint16_t blocks = static_cast<uint16_t>((static_cast<uint16_t>(d[0x38u]) << 8u) | d[0x39u]);
                    mem.write_u32(stat_va + 0x20u, static_cast<uint32_t>(blocks) * kCardSectorSize);
                    for (uint32_t k = 0u; k < 4u; ++k) mem.write_u8(stat_va + 0x28u + k, d[k]);
                    for (uint32_t k = 0u; k < 2u; ++k) mem.write_u8(stat_va + 0x2Cu + k, d[4u + k]);
                    rc = 0;
                } else {
                    rc = -4;
                }
                card_slots_[0].last_result = rc;
            }
            ctx.r[3] = static_cast<uint32_t>(rc);
            hle_return(ctx);
            return true;
        });
    }
    if (name == "CARDSetStatusAsync") {
        return bind([this](PPCContext& ctx, Memory&) {
            const int32_t chan = static_cast<int32_t>(ctx.r[3]);
            const uint32_t cb_va = ctx.r[6];
            const int32_t rc = (chan == 0 && card_slots_[0].mounted) ? 0 : -3;
            if (chan >= 0 && chan < 2) card_slots_[static_cast<size_t>(chan)].last_result = rc;
            if (cb_va != 0u) {
                pending_dvd_callbacks_.push_back({cb_va, static_cast<uint32_t>(chan), static_cast<uint32_t>(rc)});
            }
            ctx.r[3] = static_cast<uint32_t>(rc);
            hle_return(ctx);
            return true;
        });
    }

    if (is_supported_sdk_math_mem(name)) {
        return bind([name](PPCContext& ctx, Memory& mem) {
            return dispatch_sdk_math_mem(name, ctx, mem);
        });
    }
    return false;
}

size_t VjDolphinHle::register_anchors(PpcInterpreter& interp, const vj::SdkAnchorMap& anchors) {
    const size_t before = hooks_registered_;
    register_named_hook(interp, "OSInit", anchors.os_init);
    register_named_hook(interp, "OSReport", anchors.os_report);
    register_named_hook(interp, "OSPanic", anchors.os_panic);
    register_named_hook(interp, "DVDInit", anchors.dvd_init);
    register_named_hook(interp, "DVDOpen", anchors.dvd_open);
    register_named_hook(interp, "DVDFastOpen", anchors.dvd_fast_open);
    register_named_hook(interp, "DVDReadAsyncPrio", anchors.dvd_read_async_prio);
    register_named_hook(interp, "VIInit", anchors.vi_init);
    register_named_hook(interp, "VIWaitForRetrace", anchors.vi_wait_retrace);
    register_named_hook(interp, "VIGetRetraceCount", anchors.vi_get_retrace_count);
    register_named_hook(interp, "VIConfigure", anchors.vi_configure);
    register_named_hook(interp, "VISetNextFrameBuffer", anchors.vi_set_next_fb);
    register_named_hook(interp, "GXSetTexCopySrc", anchors.gx_set_tex_copy_src);
    register_named_hook(interp, "GXSetTexCopyDst", anchors.gx_set_tex_copy_dst);
    register_named_hook(interp, "GXCopyTex", anchors.gx_copy_tex);
    register_named_hook(interp, "AXInit", anchors.ax_init);
    // Verified GVFJ08 Rev 0 entry `sub_801D49C8` (2-insn stw r3,-0x70A0(r13); blr) immediately after __AXOutInit
    if (anchors.ax_init == 0x801D3288u) {
        register_named_hook(interp, "AXRegisterCallback", 0x801D49C8u);
    }
    register_named_hook(interp, "AIInitDMA", anchors.ai_init_dma);
    register_named_hook(interp, "ARInit", anchors.ar_init);
    register_named_hook(interp, "PADReset", anchors.pad_reset);
    register_named_hook(interp, "C_MTXPerspective", anchors.c_mtx_perspective);
    register_named_hook(interp, "C_MTXOrtho", anchors.c_mtx_ortho);
    return hooks_registered_ - before;
}

size_t VjDolphinHle::register_from_sdk_matches_json(PpcInterpreter& interp, const std::string& json_path) {
    std::ifstream in(json_path);
    if (!in.is_open()) return 0u;
    const std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (content.empty()) return 0u;

    auto extract_field = [](const std::string& obj, const char* key, std::string& out_val) -> bool {
        const size_t kpos = obj.find(key);
        if (kpos == std::string::npos) return false;
        size_t p = obj.find(':', kpos + std::strlen(key));
        if (p == std::string::npos) return false;
        ++p;
        while (p < obj.size() && std::isspace(static_cast<unsigned char>(obj[p]))) ++p;
        if (p >= obj.size()) return false;
        if (obj[p] == '"') {
            ++p;
            const size_t end = obj.find('"', p);
            if (end == std::string::npos) return false;
            out_val = obj.substr(p, end - p);
            return true;
        }
        const size_t start = p;
        while (p < obj.size() && (std::isalnum(static_cast<unsigned char>(obj[p])) || obj[p] == 'x' || obj[p] == 'X')) {
            ++p;
        }
        if (p == start) return false;
        out_val = obj.substr(start, p - start);
        return true;
    };

    const size_t before = hooks_registered_;
    size_t pos = 0;
    while (pos < content.size()) {
        const size_t open = content.find('{', pos);
        if (open == std::string::npos) break;
        const size_t close = content.find('}', open + 1u);
        if (close == std::string::npos) break;
        // Skip outer container objects that contain nested '{'
        const size_t inner_open = content.find('{', open + 1u);
        if (inner_open != std::string::npos && inner_open < close) {
            pos = inner_open;
            continue;
        }
        const std::string obj = content.substr(open, close - open + 1u);
        std::string addr_str;
        std::string name_str;
        if (extract_field(obj, "\"address\"", addr_str) && extract_field(obj, "\"name\"", name_str)) {
            char* endp = nullptr;
            const unsigned long long parsed = std::strtoull(addr_str.c_str(), &endp, 0);
            if (endp && *endp == '\0' && parsed >= 0x80003100ull && parsed < 0x81800000ull) {
                // Keep native PPC HVQM4 codec running during live ISO execution (prevents MmAllocCmp arena panic);
                // HVQM4 HLE hooks remain directly testable via register_sdk_hook().
                if (name_str.rfind("HVQM4", 0u) != 0u) {
                    register_named_hook(interp, name_str, static_cast<uint32_t>(parsed));
                }
            }
        }
        pos = close + 1u;
    }
    return hooks_registered_ - before;
}


// ---- Virtual GameCube Memory Card (59-block / 251-block raw format) ----
namespace {

inline void write_be16_vec(std::vector<uint8_t>& buf, size_t off, uint16_t v) noexcept {
    if (off + 1u < buf.size()) {
        buf[off + 0u] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
        buf[off + 1u] = static_cast<uint8_t>(v & 0xFFu);
    }
}

inline uint16_t read_be16_vec(const std::vector<uint8_t>& buf, size_t off) noexcept {
    if (off + 1u >= buf.size()) return 0u;
    return static_cast<uint16_t>((static_cast<uint16_t>(buf[off]) << 8u) | buf[off + 1u]);
}

inline void card_compute_checksums(const uint8_t* data, size_t len_bytes, uint16_t& out_sum, uint16_t& out_inv) noexcept {
    uint16_t s1 = 0u;
    uint16_t s2 = 0u;
    for (size_t i = 0u; i + 1u < len_bytes; i += 2u) {
        const uint16_t w = static_cast<uint16_t>((static_cast<uint16_t>(data[i]) << 8u) | data[i + 1u]);
        s1 = static_cast<uint16_t>(s1 + w);
        s2 = static_cast<uint16_t>(s2 + (w ^ 0xFFFFu));
    }
    if (s1 == 0xFFFFu) s1 = 0u;
    if (s2 == 0xFFFFu) s2 = 0u;
    out_sum = s1;
    out_inv = s2;
}

} // namespace

bool VjDolphinHle::card_ensure_image(int32_t chan, bool format_if_missing) {
    if (chan != 0) return false;
    HleCardSlot& slot = card_slots_[0];
    if (!slot.raw_image.empty()) {
        slot.formatted = true;
        return true;
    }

    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path p(card_save_path_);
    if (fs::exists(p, ec)) {
        std::ifstream in(p, std::ios::binary | std::ios::ate);
        if (in.is_open()) {
            const auto sz = static_cast<size_t>(in.tellg());
            if (sz >= static_cast<size_t>(kCard59TotalBlocks) * kCardSectorSize) {
                in.seekg(0, std::ios::beg);
                slot.raw_image.resize(sz);
                in.read(reinterpret_cast<char*>(slot.raw_image.data()), static_cast<std::streamsize>(sz));
                slot.sector_size  = kCardSectorSize;
                slot.total_blocks = static_cast<uint32_t>(sz / kCardSectorSize);
                slot.formatted    = true;
                return true;
            }
        }
    }

    if (!format_if_missing) return false;

    slot.sector_size  = kCardSectorSize;
    slot.total_blocks = kCard59TotalBlocks;
    slot.raw_image.assign(static_cast<size_t>(kCard59TotalBlocks) * kCardSectorSize, 0xFFu);

    // Sector 0: Header
    std::fill(slot.raw_image.begin(), slot.raw_image.begin() + kCardSectorSize, static_cast<uint8_t>(0x00u));
    const uint8_t serial[12] = {'G','V','F','J','0','8','V','J','C','A','R','D'};
    std::memcpy(slot.raw_image.data(), serial, 12u);
    write_be16_vec(slot.raw_image, 0x0022u, 4u); // 4 Mbit (59 blocks)
    write_be16_vec(slot.raw_image, 0x0024u, 0u); // ANSI/ASCII encoding
    uint16_t c1 = 0u, c2 = 0u;
    card_compute_checksums(slot.raw_image.data(), 0x01FCu, c1, c2);
    write_be16_vec(slot.raw_image, 0x01FCu, c1);
    write_be16_vec(slot.raw_image, 0x01FEu, c2);

    // Sector 1 & 2: Directory + Backup Directory (127 entries * 64B, 0xFF = empty)
    std::fill(slot.raw_image.begin() + kCardSectorSize, slot.raw_image.begin() + 3u * kCardSectorSize, static_cast<uint8_t>(0xFFu));
    write_be16_vec(slot.raw_image, kCardSectorSize + 0x1FFAu, 0u); // updateCounter = 0
    write_be16_vec(slot.raw_image, 2u * kCardSectorSize + 0x1FFAu, 0u);

    // Sector 3 & 4: FAT + Backup FAT (0x0000 = free)
    std::fill(slot.raw_image.begin() + 3u * kCardSectorSize, slot.raw_image.begin() + 5u * kCardSectorSize, static_cast<uint8_t>(0x00u));
    write_be16_vec(slot.raw_image, 3u * kCardSectorSize + 0x0004u, static_cast<uint16_t>(slot.total_blocks - kCardSystemBlocks));
    write_be16_vec(slot.raw_image, 4u * kCardSectorSize + 0x0004u, static_cast<uint16_t>(slot.total_blocks - kCardSystemBlocks));

    slot.formatted = true;
    card_flush_image(0);
    return true;
}

bool VjDolphinHle::card_flush_image(int32_t chan) {
    if (chan != 0 || card_slots_[0].raw_image.empty()) return false;
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path p(card_save_path_);
    if (p.has_parent_path()) {
        fs::create_directories(p.parent_path(), ec);
    }
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) return false;
    out.write(reinterpret_cast<const char*>(card_slots_[0].raw_image.data()),
              static_cast<std::streamsize>(card_slots_[0].raw_image.size()));
    return static_cast<bool>(out);
}

int32_t VjDolphinHle::card_find_file_entry(int32_t chan, const std::string& filename) const {
    if (chan != 0 || card_slots_[0].raw_image.size() < 5u * kCardSectorSize || filename.empty()) return -1;
    const uint8_t* dir = card_slots_[0].raw_image.data() + kCardSectorSize;
    for (int32_t i = 0; i < 127; ++i) {
        const uint8_t* e = dir + static_cast<size_t>(i) * 64u;
        if (e[0] == 0xFFu) continue;
        std::string cur(reinterpret_cast<const char*>(e + 0x08u), 32u);
        const size_t nul = cur.find('\0');
        if (nul != std::string::npos) cur.resize(nul);
        if (cur == filename) return i;
    }
    return -1;
}

int32_t VjDolphinHle::card_find_by_fileno(int32_t chan, int32_t file_no) const {
    if (chan != 0 || file_no < 0 || file_no >= 127) return -1;
    if (card_slots_[0].raw_image.size() < 5u * kCardSectorSize) return -1;
    const uint8_t* e = card_slots_[0].raw_image.data() + kCardSectorSize + static_cast<size_t>(file_no) * 64u;
    return (e[0] != 0xFFu) ? file_no : -1;
}

uint16_t VjDolphinHle::card_free_blocks_count(int32_t chan) const {
    if (chan != 0 || card_slots_[0].raw_image.size() < 5u * kCardSectorSize) return 0u;
    const auto& img = card_slots_[0].raw_image;
    uint16_t free_cnt = 0u;
    for (uint32_t b = kCardSystemBlocks; b < card_slots_[0].total_blocks; ++b) {
        const size_t fat_off = 3u * kCardSectorSize + 0x000Au + static_cast<size_t>(b - kCardSystemBlocks) * 2u;
        if (read_be16_vec(img, fat_off) == 0x0000u) {
            free_cnt += 1u;
        }
    }
    return free_cnt;
}

int32_t VjDolphinHle::card_create_file(int32_t chan, const std::string& filename, uint32_t byte_size, int32_t& out_file_no) {
    out_file_no = -1;
    if (chan != 0 || !card_slots_[0].mounted) return -3; // NOCARD
    if (filename.empty() || byte_size == 0u || (byte_size % kCardSectorSize) != 0u) return -2; // FATAL
    if (card_find_file_entry(0, filename) >= 0) return -7; // CARD_RESULT_EXIST

    const uint32_t need_blocks = byte_size / kCardSectorSize;
    if (card_free_blocks_count(0) < need_blocks) return -8; // CARD_RESULT_INSSPACE

    auto& img = card_slots_[0].raw_image;
    int32_t free_ent = -1;
    for (int32_t i = 0; i < 127; ++i) {
        if (img[kCardSectorSize + static_cast<size_t>(i) * 64u] == 0xFFu) {
            free_ent = i;
            break;
        }
    }
    if (free_ent < 0) return -9; // CARD_RESULT_NOENT

    std::vector<uint16_t> alloc_blocks;
    alloc_blocks.reserve(need_blocks);
    for (uint32_t b = kCardSystemBlocks; b < card_slots_[0].total_blocks && alloc_blocks.size() < need_blocks; ++b) {
        const size_t fat_off = 3u * kCardSectorSize + 0x000Au + static_cast<size_t>(b - kCardSystemBlocks) * 2u;
        if (read_be16_vec(img, fat_off) == 0x0000u) {
            alloc_blocks.push_back(static_cast<uint16_t>(b));
        }
    }
    if (alloc_blocks.size() < need_blocks) return -8;

    for (size_t k = 0u; k < alloc_blocks.size(); ++k) {
        const uint16_t cur_b  = alloc_blocks[k];
        const uint16_t next_b = (k + 1u < alloc_blocks.size()) ? alloc_blocks[k + 1u] : 0xFFFFu;
        const size_t fat_off = 3u * kCardSectorSize + 0x000Au + static_cast<size_t>(cur_b - kCardSystemBlocks) * 2u;
        write_be16_vec(img, fat_off, next_b);
        write_be16_vec(img, fat_off + kCardSectorSize, next_b);
    }

    const size_t dir_off = kCardSectorSize + static_cast<size_t>(free_ent) * 64u;
    std::fill(img.begin() + dir_off, img.begin() + dir_off + 64u, static_cast<uint8_t>(0x00u));
    img[dir_off + 0u] = 'G'; img[dir_off + 1u] = 'V'; img[dir_off + 2u] = 'F'; img[dir_off + 3u] = 'J';
    img[dir_off + 4u] = '0'; img[dir_off + 5u] = '8';
    img[dir_off + 7u] = 0x04u; // public permission
    const size_t ncpy = (std::min)(static_cast<size_t>(32u), filename.size());
    std::memcpy(img.data() + dir_off + 0x08u, filename.data(), ncpy);
    write_be16_vec(img, dir_off + 0x36u, alloc_blocks.front());
    write_be16_vec(img, dir_off + 0x38u, static_cast<uint16_t>(need_blocks));
    // Mirror to backup directory
    std::memcpy(img.data() + dir_off + kCardSectorSize, img.data() + dir_off, 64u);

    out_file_no = free_ent;
    card_flush_image(0);
    return 0;
}

int32_t VjDolphinHle::card_delete_file(int32_t chan, const std::string& filename) {
    if (chan != 0 || !card_slots_[0].mounted) return -3;
    const int32_t ent = card_find_file_entry(0, filename);
    if (ent < 0) return -4;

    auto& img = card_slots_[0].raw_image;
    const size_t dir_off = kCardSectorSize + static_cast<size_t>(ent) * 64u;
    uint16_t blk = read_be16_vec(img, dir_off + 0x36u);
    uint32_t guard = 0u;
    while (blk >= kCardSystemBlocks && blk < card_slots_[0].total_blocks && guard++ < card_slots_[0].total_blocks) {
        const size_t fat_off = 3u * kCardSectorSize + 0x000Au + static_cast<size_t>(blk - kCardSystemBlocks) * 2u;
        const uint16_t next_b = read_be16_vec(img, fat_off);
        write_be16_vec(img, fat_off, 0x0000u);
        write_be16_vec(img, fat_off + kCardSectorSize, 0x0000u);
        if (next_b == 0xFFFFu || next_b == 0x0000u) break;
        blk = next_b;
    }
    std::fill(img.begin() + dir_off, img.begin() + dir_off + 64u, static_cast<uint8_t>(0xFFu));
    std::fill(img.begin() + dir_off + kCardSectorSize, img.begin() + dir_off + kCardSectorSize + 64u, static_cast<uint8_t>(0xFFu));
    card_flush_image(0);
    return 0;
}

int32_t VjDolphinHle::card_read_file(int32_t chan, int32_t file_no, Memory& mem, uint32_t dst_va, uint32_t length, uint32_t offset) {
    if (chan != 0 || !card_slots_[0].mounted) return -3;
    if (card_find_by_fileno(0, file_no) < 0) return -4;
    if (length == 0u || !mem.is_valid_range(dst_va, length)) return -2;

    const auto& img = card_slots_[0].raw_image;
    const size_t dir_off = kCardSectorSize + static_cast<size_t>(file_no) * 64u;
    uint16_t blk = read_be16_vec(img, dir_off + 0x36u);
    const uint16_t total_file_blks = read_be16_vec(img, dir_off + 0x38u);
    const uint32_t file_bytes = static_cast<uint32_t>(total_file_blks) * kCardSectorSize;
    if (offset >= file_bytes || offset + length > file_bytes) return -11; // LIMIT

    uint32_t cur_off = 0u;
    uint32_t copied  = 0u;
    uint32_t guard   = 0u;
    while (copied < length && blk >= kCardSystemBlocks && blk < card_slots_[0].total_blocks && guard++ < card_slots_[0].total_blocks) {
        if (cur_off + kCardSectorSize > offset) {
            const uint32_t in_blk_off = (offset > cur_off) ? (offset - cur_off) : 0u;
            const uint32_t take = (std::min)(kCardSectorSize - in_blk_off, length - copied);
            const size_t img_off = static_cast<size_t>(blk) * kCardSectorSize + in_blk_off;
            for (uint32_t i = 0u; i < take; ++i) {
                mem.write_u8(dst_va + copied + i, img[img_off + i]);
            }
            copied += take;
        }
        cur_off += kCardSectorSize;
        const size_t fat_off = 3u * kCardSectorSize + 0x000Au + static_cast<size_t>(blk - kCardSystemBlocks) * 2u;
        blk = read_be16_vec(img, fat_off);
        if (blk == 0xFFFFu) break;
    }
    return (copied == length) ? 0 : -5;
}

int32_t VjDolphinHle::card_write_file(int32_t chan, int32_t file_no, const Memory& mem, uint32_t src_va, uint32_t length, uint32_t offset) {
    if (chan != 0 || !card_slots_[0].mounted) return -3;
    if (card_find_by_fileno(0, file_no) < 0) return -4;
    if (length == 0u || !mem.is_valid_range(src_va, length)) return -2;

    auto& img = card_slots_[0].raw_image;
    const size_t dir_off = kCardSectorSize + static_cast<size_t>(file_no) * 64u;
    uint16_t blk = read_be16_vec(img, dir_off + 0x36u);
    const uint16_t total_file_blks = read_be16_vec(img, dir_off + 0x38u);
    const uint32_t file_bytes = static_cast<uint32_t>(total_file_blks) * kCardSectorSize;
    if (offset >= file_bytes || offset + length > file_bytes) return -11;

    uint32_t cur_off = 0u;
    uint32_t written = 0u;
    uint32_t guard   = 0u;
    while (written < length && blk >= kCardSystemBlocks && blk < card_slots_[0].total_blocks && guard++ < card_slots_[0].total_blocks) {
        if (cur_off + kCardSectorSize > offset) {
            const uint32_t in_blk_off = (offset > cur_off) ? (offset - cur_off) : 0u;
            const uint32_t take = (std::min)(kCardSectorSize - in_blk_off, length - written);
            const size_t img_off = static_cast<size_t>(blk) * kCardSectorSize + in_blk_off;
            for (uint32_t i = 0u; i < take; ++i) {
                img[img_off + i] = mem.read_u8(src_va + written + i);
            }
            written += take;
        }
        cur_off += kCardSectorSize;
        const size_t fat_off = 3u * kCardSectorSize + 0x000Au + static_cast<size_t>(blk - kCardSystemBlocks) * 2u;
        blk = read_be16_vec(img, fat_off);
        if (blk == 0xFFFFu) break;
    }
    if (written == length) {
        card_flush_image(0);
        return 0;
    }
    return -5;
}

} // namespace vj::runtime
