#include "decompiled/vj_lift_sdk_os_boot_font_rtc.hpp"

#include <algorithm>
#include <array>

namespace vj::decompiled {

namespace {

inline void finish_return(vj::runtime::PPCContext& ctx) noexcept {
    ctx.pc = ctx.lr & 0xFFFFFFFCu;
}

inline OsBootFontRtcExecContext* extract_exec(void* user_ctx) noexcept {
    if (!user_ctx) return nullptr;
    auto* exec = static_cast<OsBootFontRtcExecContext*>(user_ctx);
    if (!exec->state || !exec->ctx || !exec->mem) return nullptr;
    return exec;
}

inline void write_sram_header_to_mem(const OsBootFontRtcState& st, vj::runtime::Memory& mem) {
    const uint32_t base = OsBootFontRtcState::kSramBufferVa;
    if (!mem.is_valid_range(base, OsBootFontRtcState::kSramTotalBytes)) return;

    // Flags byte at +0x11: bit 2 = stereo, bit 7 = progressive
    uint8_t flags = static_cast<uint8_t>(
        ((st.sound_mode & 1u) << 2u) |
        ((st.progressive_mode & 1u) << 7u));
    mem.write_u8(base + 0x11u, flags);

    // Wireless IDs at SRAM EX +0x1C (base + 20 + 0x1C = base + 0x30)
    for (size_t i = 0u; i < 4u; ++i) {
        mem.write_u16(base + 0x30u + static_cast<uint32_t>(i * 2u), st.wireless_ids[i]);
    }

    // Compute 16-bit Dolphin SRAM checksum over bytes [4..20)
    uint16_t csum = 0u;
    uint16_t inv_csum = 0u;
    for (uint32_t off = 4u; off < 20u; off += 2u) {
        const uint16_t w = mem.read_u16(base + off);
        csum     = static_cast<uint16_t>(csum + w);
        inv_csum = static_cast<uint16_t>(inv_csum + static_cast<uint16_t>(~w));
    }
    mem.write_u16(base + 0u, csum);
    mem.write_u16(base + 2u, inv_csum);
}

inline bool is_sjis_lead(uint8_t b) noexcept {
    return (b >= 0x81u && b <= 0x9Fu) || (b >= 0xE0u && b <= 0xFCu);
}

struct VerifiedEntrySpec {
    uint32_t         va;
    const char*      symbol;
    const char*      label;
    LiftedDispatchFn handler;
};

// --- OS.o handlers ---
int32_t h_os_fpr_init(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->state->fpr_initialized = true;
    for (int i = 0; i < 32; ++i) {
        e->ctx->f[i] = 0.0;
    }
    e->ctx->fpscr = 0u;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_os_get_console_type(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->ctx->r[3] = e->state->console_type;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_os_init(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    return e ? lift_os_init(*e->state, *e->ctx, *e->mem) : -1;
}

int32_t h_os_set_exception_handler(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const uint32_t exc_id = e->ctx->r[3];
    const uint32_t fn_va  = e->ctx->r[4];
    uint32_t prev = 0u;
    if (exc_id < OsBootFontRtcState::kMaxExceptions) {
        prev = e->state->exception_handlers[exc_id];
        e->state->exception_handlers[exc_id] = fn_va;
    }
    e->ctx->r[3] = prev;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_os_ps_init(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->state->ps_initialized = true;
    e->ctx->hid2 |= 0xA0000000u; // PSE + LSQE
    for (int i = 0; i < 8; ++i) {
        e->ctx->gqr[i] = 0u;
    }
    finish_return(*e->ctx);
    return 0;
}

int32_t h_os_get_di_config(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->ctx->r[3] = e->state->di_config;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_os_register_version(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    if (e->ctx->r[3] != 0u) {
        e->state->registered_versions.push_back(e->mem->read_cstring(e->ctx->r[3], 128u));
    }
    finish_return(*e->ctx);
    return 0;
}

// --- OSFont.o handlers ---
int32_t h_get_font_code(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const uint32_t str_va = e->ctx->r[3];
    if (str_va == 0u || !e->mem->is_valid_range(str_va, 1u)) {
        e->ctx->r[3] = 0u;
        finish_return(*e->ctx);
        return -1;
    }
    const uint8_t b0 = e->mem->read_u8(str_va);
    if (e->state->font_encode == 1u && is_sjis_lead(b0) && e->mem->is_valid_range(str_va + 1u, 1u)) {
        const uint8_t b1 = e->mem->read_u8(str_va + 1u);
        e->ctx->r[3] = (static_cast<uint32_t>(b0) << 8u) | static_cast<uint32_t>(b1);
    } else {
        e->ctx->r[3] = static_cast<uint32_t>(b0);
    }
    finish_return(*e->ctx);
    return 0;
}

int32_t h_decode(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    ++e->state->font_decode_calls;
    const uint32_t dst_va = e->ctx->r[4];
    const uint32_t len    = e->ctx->r[5];
    if (dst_va != 0u && len > 0u && e->mem->is_valid_range(dst_va, len)) {
        e->mem->zero_range(dst_va, len);
    }
    e->ctx->r[3] = len;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_os_get_font_encode(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->ctx->r[3] = static_cast<uint32_t>(e->state->font_encode);
    finish_return(*e->ctx);
    return 0;
}

int32_t h_read_rom(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    ++e->state->font_rom_reads;
    const uint32_t buf_va = e->ctx->r[3];
    const uint32_t len    = e->ctx->r[4];
    if (buf_va != 0u && len > 0u && e->mem->is_valid_range(buf_va, len)) {
        e->mem->zero_range(buf_va, len);
    }
    e->ctx->r[3] = 1u;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_os_load_font(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    return e ? lift_os_load_font(*e->state, *e->ctx, *e->mem) : -1;
}

int32_t h_os_get_font_texel(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    return e ? lift_os_get_font_texel(*e->state, *e->ctx, *e->mem) : -1;
}

// --- OSRtc.o handlers ---
int32_t h_write_sram_cb(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->state->sram_synced = true;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_write_sram(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    ++e->state->sram_writes;
    write_sram_header_to_mem(*e->state, *e->mem);
    e->state->sram_synced = true;
    e->ctx->r[3] = 1u;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_os_init_sram(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    return e ? lift_os_init_sram(*e->state, *e->ctx, *e->mem) : -1;
}

int32_t h_os_lock_sram(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    if (e->state->sram_locked) {
        e->ctx->r[3] = 0u;
    } else {
        e->state->sram_locked = true;
        e->ctx->r[3] = OsBootFontRtcState::kSramBufferVa;
    }
    finish_return(*e->ctx);
    return 0;
}

int32_t h_os_lock_sram_ex(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    if (e->state->sram_locked) {
        e->ctx->r[3] = 0u;
    } else {
        e->state->sram_locked = true;
        e->ctx->r[3] = OsBootFontRtcState::kSramBufferVa + OsBootFontRtcState::kSramExOffset;
    }
    finish_return(*e->ctx);
    return 0;
}

int32_t h_unlock_sram_common(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const bool commit = (e->ctx->r[3] != 0u);
    e->state->sram_locked = false;
    if (commit) {
        ++e->state->sram_writes;
        write_sram_header_to_mem(*e->state, *e->mem);
    }
    e->state->sram_synced = true;
    e->ctx->r[3] = 1u;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_os_sync_sram(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->ctx->r[3] = e->state->sram_synced ? 1u : 0u;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_os_read_rom(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    ++e->state->font_rom_reads;
    const uint32_t dst_va = e->ctx->r[3];
    const uint32_t len    = e->ctx->r[4];
    if (dst_va != 0u && len > 0u && e->mem->is_valid_range(dst_va, len)) {
        e->mem->zero_range(dst_va, len);
    }
    finish_return(*e->ctx);
    return 0;
}

int32_t h_os_get_sound_mode(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->ctx->r[3] = e->state->sound_mode;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_os_set_sound_mode(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->state->sound_mode = (e->ctx->r[3] != 0u) ? 1u : 0u;
    write_sram_header_to_mem(*e->state, *e->mem);
    finish_return(*e->ctx);
    return 0;
}

int32_t h_os_get_progressive_mode(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->ctx->r[3] = e->state->progressive_mode;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_os_set_progressive_mode(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->state->progressive_mode = (e->ctx->r[3] != 0u) ? 1u : 0u;
    write_sram_header_to_mem(*e->state, *e->mem);
    finish_return(*e->ctx);
    return 0;
}

int32_t h_os_get_wireless_id(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const uint32_t chan = e->ctx->r[3];
    e->ctx->r[3] = (chan < 4u) ? static_cast<uint32_t>(e->state->wireless_ids[chan]) : 0u;
    finish_return(*e->ctx);
    return 0;
}

// --- OSReset.o / OSResetSW.o handlers ---
int32_t h_os_register_reset_fn(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    if (e->ctx->r[3] != 0u) {
        e->state->reset_info_list.push_back(e->ctx->r[3]);
    }
    finish_return(*e->ctx);
    return 0;
}

int32_t h_reset_internal(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    ++e->state->reset_calls;
    e->state->hot_reset_code = e->ctx->r[3];
    finish_return(*e->ctx);
    return 0;
}

int32_t h_os_do_hot_reset(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    ++e->state->reset_calls;
    e->state->hot_reset_code = e->ctx->r[3];
    finish_return(*e->ctx);
    return 0;
}

int32_t h_os_reset_system(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    return e ? lift_os_reset_system(*e->state, *e->ctx, *e->mem) : -1;
}

int32_t h_os_get_reset_code(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->ctx->r[3] = e->state->hot_reset_code;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_os_reset_sw_irq(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    ++e->state->reset_sw_irq_count;
    e->state->reset_button_pressed = true;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_os_get_reset_btn(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->ctx->r[3] = e->state->reset_button_pressed ? 1u : 0u;
    finish_return(*e->ctx);
    return 0;
}

// --- OSError.o handlers ---
int32_t h_os_report(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    std::string msg = (e->ctx->r[3] != 0u) ? e->mem->read_cstring(e->ctx->r[3], 256u) : std::string{};
    e->state->os_report_log.push_back(std::move(msg));
    finish_return(*e->ctx);
    return 0;
}

int32_t h_os_panic(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->state->panicked = true;
    e->state->last_panic_message = (e->ctx->r[5] != 0u)
        ? e->mem->read_cstring(e->ctx->r[5], 256u)
        : std::string("OSPanic");
    e->ctx->panic_halted = true;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_os_set_error_handler(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const uint32_t err_kind = e->ctx->r[3];
    const uint32_t fn_va    = e->ctx->r[4];
    uint32_t prev = 0u;
    if (err_kind < OsBootFontRtcState::kMaxErrorHandlers) {
        prev = e->state->error_handlers[err_kind];
        e->state->error_handlers[err_kind] = fn_va;
    }
    e->ctx->r[3] = prev;
    finish_return(*e->ctx);
    return 0;
}

constexpr std::array<VerifiedEntrySpec, sdk_os_boot_anchors::kTotalVerifiedSymbols> kVerifiedEntries = {{
    // OS.o
    { sdk_os_boot_anchors::kOSFPRInit,               "__OSFPRInit",                "OS::__OSFPRInit",                &h_os_fpr_init },
    { sdk_os_boot_anchors::kOSGetConsoleType,        "OSGetConsoleType",           "OS::OSGetConsoleType",           &h_os_get_console_type },
    { sdk_os_boot_anchors::kOSInit,                  "OSInit",                     "OS::OSInit",                     &h_os_init },
    { sdk_os_boot_anchors::kOSSetExceptionHandler,   "__OSSetExceptionHandler",    "OS::__OSSetExceptionHandler",    &h_os_set_exception_handler },
    { sdk_os_boot_anchors::kOSPSInit,                "__OSPSInit",                 "OS::__OSPSInit",                 &h_os_ps_init },
    { sdk_os_boot_anchors::kOSGetDIConfig,           "__OSGetDIConfig",            "OS::__OSGetDIConfig",            &h_os_get_di_config },
    { sdk_os_boot_anchors::kOSRegisterVersion,       "OSRegisterVersion",          "OS::OSRegisterVersion",          &h_os_register_version },
    // OSFont.o
    { sdk_os_boot_anchors::kGetFontCode,             "GetFontCode",                "OSFont::GetFontCode",            &h_get_font_code },
    { sdk_os_boot_anchors::kDecode,                  "Decode",                     "OSFont::Decode",                 &h_decode },
    { sdk_os_boot_anchors::kOSGetFontEncode,         "OSGetFontEncode",            "OSFont::OSGetFontEncode",        &h_os_get_font_encode },
    { sdk_os_boot_anchors::kReadROM,                 "ReadROM",                    "OSFont::ReadROM",                &h_read_rom },
    { sdk_os_boot_anchors::kOSLoadFont,              "OSLoadFont",                 "OSFont::OSLoadFont",             &h_os_load_font },
    { sdk_os_boot_anchors::kOSGetFontTexel,          "OSGetFontTexel",             "OSFont::OSGetFontTexel",         &h_os_get_font_texel },
    // OSRtc.o
    { sdk_os_boot_anchors::kWriteSramCallback,       "WriteSramCallback",          "OSRtc::WriteSramCallback",       &h_write_sram_cb },
    { sdk_os_boot_anchors::kWriteSram,               "WriteSram",                  "OSRtc::WriteSram",               &h_write_sram },
    { sdk_os_boot_anchors::kOSInitSram,              "__OSInitSram",               "OSRtc::__OSInitSram",            &h_os_init_sram },
    { sdk_os_boot_anchors::kOSLockSram,              "__OSLockSram",               "OSRtc::__OSLockSram",            &h_os_lock_sram },
    { sdk_os_boot_anchors::kOSLockSramEx,            "__OSLockSramEx",             "OSRtc::__OSLockSramEx",          &h_os_lock_sram_ex },
    { sdk_os_boot_anchors::kUnlockSram,              "UnlockSram",                 "OSRtc::UnlockSram",              &h_unlock_sram_common },
    { sdk_os_boot_anchors::kOSUnlockSram,            "__OSUnlockSram",             "OSRtc::__OSUnlockSram",          &h_unlock_sram_common },
    { sdk_os_boot_anchors::kOSUnlockSramEx,          "__OSUnlockSramEx",           "OSRtc::__OSUnlockSramEx",        &h_unlock_sram_common },
    { sdk_os_boot_anchors::kOSSyncSram,              "__OSSyncSram",               "OSRtc::__OSSyncSram",            &h_os_sync_sram },
    { sdk_os_boot_anchors::kOSReadROM,               "__OSReadROM",                "OSRtc::__OSReadROM",             &h_os_read_rom },
    { sdk_os_boot_anchors::kOSGetSoundMode,          "OSGetSoundMode",             "OSRtc::OSGetSoundMode",          &h_os_get_sound_mode },
    { sdk_os_boot_anchors::kOSSetSoundMode,          "OSSetSoundMode",             "OSRtc::OSSetSoundMode",          &h_os_set_sound_mode },
    { sdk_os_boot_anchors::kOSGetProgressiveMode,    "OSGetProgressiveMode",       "OSRtc::OSGetProgressiveMode",    &h_os_get_progressive_mode },
    { sdk_os_boot_anchors::kOSSetProgressiveMode,    "OSSetProgressiveMode",       "OSRtc::OSSetProgressiveMode",    &h_os_set_progressive_mode },
    { sdk_os_boot_anchors::kOSGetWirelessID,         "OSGetWirelessID",            "OSRtc::OSGetWirelessID",         &h_os_get_wireless_id },
    // OSReset.o
    { sdk_os_boot_anchors::kOSRegisterResetFunction, "OSRegisterResetFunction",    "OSReset::OSRegisterResetFunction",&h_os_register_reset_fn },
    { sdk_os_boot_anchors::kReset,                   "Reset",                      "OSReset::Reset",                 &h_reset_internal },
    { sdk_os_boot_anchors::kOSDoHotReset,            "__OSDoHotReset",             "OSReset::__OSDoHotReset",        &h_os_do_hot_reset },
    { sdk_os_boot_anchors::kOSResetSystem,           "OSResetSystem",              "OSReset::OSResetSystem",         &h_os_reset_system },
    { sdk_os_boot_anchors::kOSGetResetCode,          "OSGetResetCode",             "OSReset::OSGetResetCode",        &h_os_get_reset_code },
    // OSResetSW.o
    { sdk_os_boot_anchors::kOSResetSWIrqHandler,     "__OSResetSWInterruptHandler","OSResetSW::__OSResetSWInterruptHandler", &h_os_reset_sw_irq },
    { sdk_os_boot_anchors::kOSGetResetButtonState,   "OSGetResetButtonState",      "OSResetSW::OSGetResetButtonState", &h_os_get_reset_btn },
    // OSError.o
    { sdk_os_boot_anchors::kOSReport,                "OSReport",                   "OSError::OSReport",              &h_os_report },
    { sdk_os_boot_anchors::kOSPanic,                 "OSPanic",                    "OSError::OSPanic",               &h_os_panic },
    { sdk_os_boot_anchors::kOSSetErrorHandler,       "OSSetErrorHandler",          "OSError::OSSetErrorHandler",     &h_os_set_error_handler }
}};

} // namespace

void OsBootFontRtcState::reset() noexcept {
    *this = OsBootFontRtcState{};
}

int32_t lift_os_init(OsBootFontRtcState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem) {
    st.os_initialized  = true;
    st.fpr_initialized = true;
    st.ps_initialized  = true;
    st.sram_initialized = true;
    // Populate Dolphin OS low-memory boot globals (kGcRamBase + 0x002C console type, 0x00F8 bus clock, 0x00FC cpu clock)
    mem.write_u32(vj::runtime::kGcRamBase + 0x002Cu, st.console_type);
    mem.write_u32(vj::runtime::kGcRamBase + 0x0028u, vj::runtime::kGcRamSize);
    mem.write_u32(vj::runtime::kGcRamBase + 0x00F8u, 162000000u);
    mem.write_u32(vj::runtime::kGcRamBase + 0x00FCu, 486000000u);
    write_sram_header_to_mem(st, mem);
    finish_return(ctx);
    return 0;
}

int32_t lift_os_load_font(OsBootFontRtcState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem) {
    const uint32_t hdr_va = ctx.r[3];
    if (hdr_va == 0u || !mem.is_valid_range(hdr_va, 48u)) {
        ctx.r[3] = 0u;
        finish_return(ctx);
        return -1;
    }
    st.loaded_font_header_va = hdr_va;
    // Populate standard Dolphin OSFontHeader (Big-Endian)
    mem.write_u16(hdr_va + 0x00u, st.font_encode); // fontType (0=ANSI, 1=SJIS)
    mem.write_u16(hdr_va + 0x02u, 0x0020u);        // firstChar
    mem.write_u16(hdr_va + 0x04u, 0xFFFFu);        // lastChar
    mem.write_u16(hdr_va + 0x06u, 0x003Fu);        // invalChar ('?')
    mem.write_u16(hdr_va + 0x08u, 20u);            // ascent
    mem.write_u16(hdr_va + 0x0Au, 4u);             // descent
    mem.write_u16(hdr_va + 0x0Cu, 24u);            // width
    mem.write_u16(hdr_va + 0x0Eu, 24u);            // leading
    mem.write_u16(hdr_va + 0x10u, 24u);            // cellWidth
    mem.write_u16(hdr_va + 0x12u, 24u);            // cellHeight
    mem.write_u32(hdr_va + 0x14u, 0x20000u);       // sheetSize
    mem.write_u16(hdr_va + 0x18u, 0u);             // sheetFormat (GX_TF_I4)
    mem.write_u16(hdr_va + 0x1Au, 21u);            // sheetColumn
    mem.write_u16(hdr_va + 0x1Cu, 21u);            // sheetRow
    mem.write_u16(hdr_va + 0x1Eu, 512u);           // sheetWidth
    mem.write_u16(hdr_va + 0x20u, 512u);           // sheetHeight
    ctx.r[3] = 1u; // TRUE
    finish_return(ctx);
    return 0;
}

int32_t lift_os_get_font_texel(OsBootFontRtcState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem) {
    const uint32_t str_va    = ctx.r[3];
    const uint32_t image_va  = ctx.r[4];
    const uint32_t width_out = ctx.r[7];
    if (str_va == 0u || !mem.is_valid_range(str_va, 1u)) {
        ctx.r[3] = str_va;
        finish_return(ctx);
        return -1;
    }
    ++st.font_texel_calls;
    const uint8_t b0 = mem.read_u8(str_va);
    const bool two_byte = (st.font_encode == 1u) && is_sjis_lead(b0) && mem.is_valid_range(str_va + 1u, 1u);
    const uint32_t adv = two_byte ? 2u : 1u;
    const uint32_t glyph_w = two_byte ? 24u : 12u;

    if (image_va != 0u && mem.is_valid_range(image_va, 32u)) {
        // Synthesize deterministic non-zero I4 glyph tile
        for (uint32_t i = 0u; i < 32u; ++i) {
            mem.write_u8(image_va + i, static_cast<uint8_t>((b0 ^ (i * 17u)) & 0xFFu));
        }
    }
    if (width_out != 0u && mem.is_valid_range(width_out, 4u)) {
        mem.write_u32(width_out, glyph_w);
    }

    ctx.r[3] = str_va + adv;
    finish_return(ctx);
    return 0;
}

int32_t lift_os_init_sram(OsBootFontRtcState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem) {
    st.sram_initialized = true;
    st.sram_locked      = false;
    st.sram_synced      = true;
    write_sram_header_to_mem(st, mem);
    finish_return(ctx);
    return 0;
}

int32_t lift_os_reset_system(OsBootFontRtcState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory&) {
    ++st.reset_calls;
    st.last_reset_mode = ctx.r[3];
    st.hot_reset_code  = ctx.r[4];
    finish_return(ctx);
    return 0;
}

size_t register_os_boot_font_rtc_known_entries(DecompDispatchRegistry& reg) {
    size_t count = 0u;
    for (const auto& spec : kVerifiedEntries) {
        if (reg.register_known_entry_point(spec.va, spec.symbol)) {
            ++count;
        }
    }
    return count;
}

size_t register_os_boot_font_rtc_hooks(DecompDispatchRegistry& reg, bool allow_override) {
    size_t count = 0u;
    for (const auto& spec : kVerifiedEntries) {
        if (reg.register_handler(spec.va, spec.label, spec.handler, allow_override) ==
            DispatchRegisterStatus::Ok) {
            ++count;
        }
    }
    return count;
}

} // namespace vj::decompiled
