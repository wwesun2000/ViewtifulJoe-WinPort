#include "decompiled/vj_lift_sdk_card_subsystem.hpp"

#include <algorithm>
#include <array>

namespace vj::decompiled {

namespace {

inline void finish_return(vj::runtime::PPCContext& ctx) noexcept {
    ctx.pc = ctx.lr & 0xFFFFFFFCu;
}

inline CardSubsystemExecContext* extract_exec(void* user_ctx) noexcept {
    if (!user_ctx) return nullptr;
    auto* exec = static_cast<CardSubsystemExecContext*>(user_ctx);
    if (!exec->state || !exec->ctx || !exec->mem) return nullptr;
    return exec;
}

inline bool valid_chan(int32_t chan) noexcept {
    return chan >= 0 && static_cast<size_t>(chan) < CardSubsystemState::kNumSlots;
}

inline uint32_t count_free_files(const VirtualCardSlot& slot) noexcept {
    uint32_t free_cnt = 0u;
    for (const auto& f : slot.files) {
        if (!f.used) ++free_cnt;
    }
    return free_cnt;
}

struct VerifiedEntrySpec {
    uint32_t         va;
    const char*      symbol;
    const char*      label;
    LiftedDispatchFn handler;
};

// --- CARDBios.o handlers ---
int32_t h_card_init(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->state->initialized = true;
    e->state->slots[0].inserted = true;
    e->state->slots[0].last_result = card_result::kReady;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_card_get_font_encode(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->ctx->r[3] = static_cast<uint32_t>(e->state->font_encode);
    finish_return(*e->ctx);
    return 0;
}

int32_t h_card_set_disk_id(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    for (auto& slot : e->state->slots) {
        slot.disk_id_va = e->ctx->r[3];
    }
    finish_return(*e->ctx);
    return 0;
}

int32_t h_card_get_result_code(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const int32_t chan = static_cast<int32_t>(e->ctx->r[3]);
    const int32_t res  = valid_chan(chan)
        ? e->state->slots[static_cast<size_t>(chan)].last_result
        : card_result::kFatal;
    e->ctx->r[3] = static_cast<uint32_t>(res);
    finish_return(*e->ctx);
    return 0;
}

int32_t h_card_free_blocks(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const int32_t  chan         = static_cast<int32_t>(e->ctx->r[3]);
    const uint32_t bytes_out_va = e->ctx->r[4];
    const uint32_t files_out_va = e->ctx->r[5];
    if (!valid_chan(chan)) {
        e->ctx->r[3] = static_cast<uint32_t>(card_result::kFatal);
        finish_return(*e->ctx);
        return -1;
    }
    const auto& slot = e->state->slots[static_cast<size_t>(chan)];
    if (!slot.mounted) {
        e->ctx->r[3] = static_cast<uint32_t>(card_result::kNoCard);
        finish_return(*e->ctx);
        return 0;
    }
    if (bytes_out_va != 0u && e->mem->is_valid_range(bytes_out_va, 4u)) {
        e->mem->write_u32(bytes_out_va, slot.free_blocks * VirtualCardSlot::kSectorSize);
    }
    if (files_out_va != 0u && e->mem->is_valid_range(files_out_va, 4u)) {
        e->mem->write_u32(files_out_va, count_free_files(slot));
    }
    e->ctx->r[3] = static_cast<uint32_t>(card_result::kReady);
    finish_return(*e->ctx);
    return 0;
}

int32_t h_card_read_status(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const int32_t  chan   = static_cast<int32_t>(e->ctx->r[3]);
    const uint32_t out_va = e->ctx->r[4];
    if (valid_chan(chan) && out_va != 0u && e->mem->is_valid_range(out_va, 1u)) {
        e->mem->write_u8(out_va, e->state->slots[static_cast<size_t>(chan)].status_reg);
        e->ctx->r[3] = static_cast<uint32_t>(card_result::kReady);
    } else {
        e->ctx->r[3] = static_cast<uint32_t>(card_result::kFatal);
    }
    finish_return(*e->ctx);
    return 0;
}

int32_t h_card_clear_status(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const int32_t chan = static_cast<int32_t>(e->ctx->r[3]);
    if (valid_chan(chan)) {
        e->state->slots[static_cast<size_t>(chan)].status_reg = 0x01u;
        e->ctx->r[3] = static_cast<uint32_t>(card_result::kReady);
    } else {
        e->ctx->r[3] = static_cast<uint32_t>(card_result::kFatal);
    }
    finish_return(*e->ctx);
    return 0;
}

int32_t h_card_sync(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const int32_t chan = static_cast<int32_t>(e->ctx->r[3]);
    const int32_t res  = valid_chan(chan)
        ? e->state->slots[static_cast<size_t>(chan)].last_result
        : card_result::kFatal;
    e->ctx->r[3] = static_cast<uint32_t>(res);
    finish_return(*e->ctx);
    return 0;
}

int32_t h_card_get_ctrl_block(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const int32_t chan = static_cast<int32_t>(e->ctx->r[3]);
    if (!valid_chan(chan) || !e->state->slots[static_cast<size_t>(chan)].mounted) {
        e->ctx->r[3] = static_cast<uint32_t>(card_result::kNoCard);
    } else {
        e->state->slots[static_cast<size_t>(chan)].locked = true;
        e->ctx->r[3] = static_cast<uint32_t>(card_result::kReady);
    }
    finish_return(*e->ctx);
    return 0;
}

int32_t h_card_put_ctrl_block(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const int32_t chan = static_cast<int32_t>(e->ctx->r[3]);
    const int32_t res  = static_cast<int32_t>(e->ctx->r[4]);
    if (valid_chan(chan)) {
        auto& slot = e->state->slots[static_cast<size_t>(chan)];
        slot.locked = false;
        slot.last_result = res;
    }
    e->ctx->r[3] = static_cast<uint32_t>(res);
    finish_return(*e->ctx);
    return 0;
}

int32_t h_card_erase_sector(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const int32_t chan = static_cast<int32_t>(e->ctx->r[3]);
    if (valid_chan(chan)) {
        ++e->state->slots[static_cast<size_t>(chan)].erase_ops;
        e->ctx->r[3] = static_cast<uint32_t>(card_result::kReady);
    } else {
        e->ctx->r[3] = static_cast<uint32_t>(card_result::kFatal);
    }
    finish_return(*e->ctx);
    return 0;
}

int32_t h_card_ready_noop(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->ctx->r[3] = static_cast<uint32_t>(card_result::kReady);
    finish_return(*e->ctx);
    return 0;
}

int32_t h_card_on_reset(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->ctx->r[3] = 1u; // TRUE
    finish_return(*e->ctx);
    return 0;
}

// --- CARDCheck.o handlers ---
int32_t h_card_checksum(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    return e ? lift_card_checksum(*e->state, *e->ctx, *e->mem) : -1;
}

int32_t h_card_check_common(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const int32_t chan = static_cast<int32_t>(e->ctx->r[3]);
    if (!valid_chan(chan) || !e->state->slots[static_cast<size_t>(chan)].mounted) {
        e->ctx->r[3] = static_cast<uint32_t>(card_result::kNoCard);
    } else if (!e->state->slots[static_cast<size_t>(chan)].formatted) {
        e->state->slots[static_cast<size_t>(chan)].last_result = card_result::kBroken;
        e->ctx->r[3] = static_cast<uint32_t>(card_result::kBroken);
    } else {
        e->state->slots[static_cast<size_t>(chan)].last_result = card_result::kReady;
        e->ctx->r[3] = static_cast<uint32_t>(card_result::kReady);
    }
    finish_return(*e->ctx);
    return 0;
}

// --- CARDMount.o handlers ---
int32_t h_is_card(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const uint32_t id = e->ctx->r[3];
    // Nintendo Memory Card IDs have upper 16 bits == 0x0000 and low byte in {0x04,0x08,0x10,0x20,0x40}
    const bool ok = ((id & 0xFFFF0000u) == 0u) && (id != 0u);
    e->ctx->r[3] = ok ? 1u : 0u;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_card_probe_ex(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const int32_t  chan     = static_cast<int32_t>(e->ctx->r[3]);
    const uint32_t mem_va   = e->ctx->r[4];
    const uint32_t sec_va   = e->ctx->r[5];
    if (!valid_chan(chan) || !e->state->slots[static_cast<size_t>(chan)].inserted) {
        e->ctx->r[3] = static_cast<uint32_t>(card_result::kNoCard);
        finish_return(*e->ctx);
        return 0;
    }
    if (mem_va != 0u && e->mem->is_valid_range(mem_va, 4u)) {
        e->mem->write_u32(mem_va, VirtualCardSlot::kMemSizeMb);
    }
    if (sec_va != 0u && e->mem->is_valid_range(sec_va, 4u)) {
        e->mem->write_u32(sec_va, VirtualCardSlot::kSectorSize);
    }
    e->ctx->r[3] = static_cast<uint32_t>(card_result::kReady);
    finish_return(*e->ctx);
    return 0;
}

int32_t h_card_mount_async(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    return e ? lift_card_mount_async(*e->state, *e->ctx, *e->mem) : -1;
}

int32_t h_card_unmount(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const int32_t chan = static_cast<int32_t>(e->ctx->r[3]);
    if (!valid_chan(chan)) {
        e->ctx->r[3] = static_cast<uint32_t>(card_result::kFatal);
    } else {
        auto& slot = e->state->slots[static_cast<size_t>(chan)];
        slot.mounted = false;
        slot.last_result = card_result::kReady;
        e->ctx->r[3] = static_cast<uint32_t>(card_result::kReady);
    }
    finish_return(*e->ctx);
    return 0;
}

// --- CARDFormat / Create / Read / Write ---
int32_t h_card_format_async(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    return e ? lift_card_format_async(*e->state, *e->ctx, *e->mem) : -1;
}

int32_t h_card_create_async(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    return e ? lift_card_create_async(*e->state, *e->ctx, *e->mem) : -1;
}

int32_t h_card_read_async(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    return e ? lift_card_read_async(*e->state, *e->ctx, *e->mem) : -1;
}

int32_t h_card_write_async(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    return e ? lift_card_write_async(*e->state, *e->ctx, *e->mem) : -1;
}

constexpr std::array<VerifiedEntrySpec, sdk_card_anchors::kTotalVerifiedSymbols> kVerifiedEntries = {{
    // CARDBios.o
    { sdk_card_anchors::kCARDSyncCallback,      "__CARDSyncCallback",      "CARDBios::__CARDSyncCallback",      &h_card_ready_noop },
    { sdk_card_anchors::kCARDExtHandler,        "__CARDExtHandler",        "CARDBios::__CARDExtHandler",        &h_card_ready_noop },
    { sdk_card_anchors::kCARDExiHandler,        "__CARDExiHandler",        "CARDBios::__CARDExiHandler",        &h_card_ready_noop },
    { sdk_card_anchors::kCARDTxHandler,         "__CARDTxHandler",         "CARDBios::__CARDTxHandler",         &h_card_ready_noop },
    { sdk_card_anchors::kCARDUnlockedHandler,   "__CARDUnlockedHandler",   "CARDBios::__CARDUnlockedHandler",   &h_card_ready_noop },
    { sdk_card_anchors::kCARDEnableInterrupt,   "__CARDEnableInterrupt",   "CARDBios::__CARDEnableInterrupt",   &h_card_ready_noop },
    { sdk_card_anchors::kCARDReadStatus,        "__CARDReadStatus",        "CARDBios::__CARDReadStatus",        &h_card_read_status },
    { sdk_card_anchors::kCARDClearStatus,       "__CARDClearStatus",       "CARDBios::__CARDClearStatus",       &h_card_clear_status },
    { sdk_card_anchors::kCARDTimeoutHandler,    "TimeoutHandler",          "CARDBios::TimeoutHandler",          &h_card_ready_noop },
    { sdk_card_anchors::kCARDRetry,             "Retry",                   "CARDBios::Retry",                   &h_card_ready_noop },
    { sdk_card_anchors::kCARDUnlockedCallback,  "UnlockedCallback",        "CARDBios::UnlockedCallback",        &h_card_ready_noop },
    { sdk_card_anchors::kCARDStart,             "__CARDStart",             "CARDBios::__CARDStart",             &h_card_ready_noop },
    { sdk_card_anchors::kCARDReadSegment,       "__CARDReadSegment",       "CARDBios::__CARDReadSegment",       &h_card_ready_noop },
    { sdk_card_anchors::kCARDWritePage,         "__CARDWritePage",         "CARDBios::__CARDWritePage",         &h_card_ready_noop },
    { sdk_card_anchors::kCARDEraseSector,       "__CARDEraseSector",       "CARDBios::__CARDEraseSector",       &h_card_erase_sector },
    { sdk_card_anchors::kCARDInit,              "CARDInit",                "CARDBios::CARDInit",                &h_card_init },
    { sdk_card_anchors::kCARDGetFontEncode,     "__CARDGetFontEncode",     "CARDBios::__CARDGetFontEncode",     &h_card_get_font_encode },
    { sdk_card_anchors::kCARDSetDiskID,         "__CARDSetDiskID",         "CARDBios::__CARDSetDiskID",         &h_card_set_disk_id },
    { sdk_card_anchors::kCARDGetControlBlock,   "__CARDGetControlBlock",   "CARDBios::__CARDGetControlBlock",   &h_card_get_ctrl_block },
    { sdk_card_anchors::kCARDPutControlBlock,   "__CARDPutControlBlock",   "CARDBios::__CARDPutControlBlock",   &h_card_put_ctrl_block },
    { sdk_card_anchors::kCARDGetResultCode,     "CARDGetResultCode",       "CARDBios::CARDGetResultCode",       &h_card_get_result_code },
    { sdk_card_anchors::kCARDFreeBlocks,        "CARDFreeBlocks",          "CARDBios::CARDFreeBlocks",          &h_card_free_blocks },
    { sdk_card_anchors::kCARDSync,              "__CARDSync",              "CARDBios::__CARDSync",              &h_card_sync },
    { sdk_card_anchors::kCARDOnReset,           "OnReset",                 "CARDBios::OnReset",                 &h_card_on_reset },
    // CARDCheck.o
    { sdk_card_anchors::kCARDCheckSum,          "__CARDCheckSum",          "CARDCheck::__CARDCheckSum",         &h_card_checksum },
    { sdk_card_anchors::kVerifyID,              "VerifyID",                "CARDCheck::VerifyID",               &h_card_check_common },
    { sdk_card_anchors::kVerifyDir,             "VerifyDir",               "CARDCheck::VerifyDir",              &h_card_check_common },
    { sdk_card_anchors::kVerifyFAT,             "VerifyFAT",               "CARDCheck::VerifyFAT",              &h_card_check_common },
    { sdk_card_anchors::kCARDVerify,            "__CARDVerify",            "CARDCheck::__CARDVerify",           &h_card_check_common },
    { sdk_card_anchors::kCARDCheckExAsync,      "CARDCheckExAsync",        "CARDCheck::CARDCheckExAsync",       &h_card_check_common },
    { sdk_card_anchors::kCARDCheck,             "CARDCheck",               "CARDCheck::CARDCheck",              &h_card_check_common },
    // CARDMount.o
    { sdk_card_anchors::kIsCard,                "IsCard",                  "CARDMount::IsCard",                 &h_is_card },
    { sdk_card_anchors::kCARDProbeEx,           "CARDProbeEx",             "CARDMount::CARDProbeEx",            &h_card_probe_ex },
    { sdk_card_anchors::kDoMount,               "DoMount",                 "CARDMount::DoMount",                &h_card_mount_async },
    { sdk_card_anchors::kCARDMountCallback,     "__CARDMountCallback",     "CARDMount::__CARDMountCallback",    &h_card_ready_noop },
    { sdk_card_anchors::kCARDMountAsync,        "CARDMountAsync",          "CARDMount::CARDMountAsync",         &h_card_mount_async },
    { sdk_card_anchors::kDoUnmount,             "DoUnmount",               "CARDMount::DoUnmount",              &h_card_unmount },
    { sdk_card_anchors::kCARDUnmount,           "CARDUnmount",             "CARDMount::CARDUnmount",            &h_card_unmount },
    // CARDCreate.o
    { sdk_card_anchors::kCreateCallbackFat,     "CreateCallbackFat",       "CARDCreate::CreateCallbackFat",     &h_card_ready_noop },
    { sdk_card_anchors::kCARDCreateAsync,       "CARDCreateAsync",         "CARDCreate::CARDCreateAsync",       &h_card_create_async },
    // CARDRead.o
    { sdk_card_anchors::kCARDSeek,              "__CARDSeek",              "CARDRead::__CARDSeek",              &h_card_ready_noop },
    { sdk_card_anchors::kReadCallback,          "ReadCallback",            "CARDRead::ReadCallback",            &h_card_ready_noop },
    { sdk_card_anchors::kCARDReadAsync,         "CARDReadAsync",           "CARDRead::CARDReadAsync",           &h_card_read_async },
    // CARDWrite.o
    { sdk_card_anchors::kWriteCallback,         "WriteCallback",           "CARDWrite::WriteCallback",          &h_card_ready_noop },
    { sdk_card_anchors::kEraseCallback,         "EraseCallback",           "CARDWrite::EraseCallback",          &h_card_ready_noop },
    { sdk_card_anchors::kCARDWriteAsync,        "CARDWriteAsync",          "CARDWrite::CARDWriteAsync",         &h_card_write_async },
    // CARDFormat.o
    { sdk_card_anchors::kFormatCallback,        "FormatCallback",          "CARDFormat::FormatCallback",        &h_card_ready_noop },
    { sdk_card_anchors::kCARDFormatRegionAsync, "__CARDFormatRegionAsync", "CARDFormat::__CARDFormatRegionAsync", &h_card_format_async },
    { sdk_card_anchors::kCARDFormatAsync,       "CARDFormatAsync",         "CARDFormat::CARDFormatAsync",       &h_card_format_async }
}};

} // namespace

void CardSubsystemState::reset() noexcept {
    *this = CardSubsystemState{};
}

int32_t lift_card_checksum(CardSubsystemState&, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem) {
    const uint32_t ptr_va  = ctx.r[3];
    const uint32_t len     = ctx.r[4];
    const uint32_t c1_va   = ctx.r[5];
    const uint32_t c2_va   = ctx.r[6];
    if (ptr_va == 0u || (len & 1u) != 0u || !mem.is_valid_range(ptr_va, len)) {
        finish_return(ctx);
        return -1;
    }
    uint16_t c1 = 0u;
    uint16_t c2 = 0u;
    for (uint32_t off = 0u; off < len; off += 2u) {
        const uint16_t w = mem.read_u16(ptr_va + off);
        c1 = static_cast<uint16_t>(c1 + w);
        c2 = static_cast<uint16_t>(c2 + static_cast<uint16_t>(~w));
    }
    if (c1 == 0xFFFFu) c1 = 0u;
    if (c2 == 0xFFFFu) c2 = 0u;
    if (c1_va != 0u && mem.is_valid_range(c1_va, 2u)) mem.write_u16(c1_va, c1);
    if (c2_va != 0u && mem.is_valid_range(c2_va, 2u)) mem.write_u16(c2_va, c2);
    finish_return(ctx);
    return 0;
}

int32_t lift_card_mount_async(CardSubsystemState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory&) {
    const int32_t  chan     = static_cast<int32_t>(ctx.r[3]);
    const uint32_t work_va  = ctx.r[4];
    if (!valid_chan(chan) || !st.slots[static_cast<size_t>(chan)].inserted) {
        ctx.r[3] = static_cast<uint32_t>(card_result::kNoCard);
        finish_return(ctx);
        return 0;
    }
    auto& slot = st.slots[static_cast<size_t>(chan)];
    slot.mounted      = true;
    slot.work_area_va = work_va;
    slot.last_result  = slot.formatted ? card_result::kReady : card_result::kBroken;
    ctx.r[3] = static_cast<uint32_t>(slot.last_result);
    finish_return(ctx);
    return 0;
}

int32_t lift_card_format_async(CardSubsystemState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory&) {
    const int32_t chan = static_cast<int32_t>(ctx.r[3]);
    if (!valid_chan(chan) || !st.slots[static_cast<size_t>(chan)].mounted) {
        ctx.r[3] = static_cast<uint32_t>(card_result::kNoCard);
        finish_return(ctx);
        return 0;
    }
    auto& slot = st.slots[static_cast<size_t>(chan)];
    slot.formatted   = true;
    slot.free_blocks = VirtualCardSlot::kTotalUserBlocks;
    for (auto& f : slot.files) {
        f = VirtualCardFile{};
    }
    slot.last_result = card_result::kReady;
    ctx.r[3] = static_cast<uint32_t>(card_result::kReady);
    finish_return(ctx);
    return 0;
}

int32_t lift_card_create_async(CardSubsystemState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem) {
    const int32_t  chan         = static_cast<int32_t>(ctx.r[3]);
    const uint32_t name_va      = ctx.r[4];
    const uint32_t byte_len     = ctx.r[5];
    const uint32_t file_info_va = ctx.r[6];
    if (!valid_chan(chan) || !st.slots[static_cast<size_t>(chan)].mounted) {
        ctx.r[3] = static_cast<uint32_t>(card_result::kNoCard);
        finish_return(ctx);
        return 0;
    }
    auto& slot = st.slots[static_cast<size_t>(chan)];
    if (!slot.formatted) {
        slot.last_result = card_result::kBroken;
        ctx.r[3] = static_cast<uint32_t>(card_result::kBroken);
        finish_return(ctx);
        return 0;
    }
    const std::string name = (name_va != 0u) ? mem.read_cstring(name_va, 32u) : std::string{};
    if (name.empty() || byte_len == 0u || (byte_len % VirtualCardSlot::kSectorSize) != 0u) {
        slot.last_result = card_result::kFatal;
        ctx.r[3] = static_cast<uint32_t>(card_result::kFatal);
        finish_return(ctx);
        return 0;
    }
    for (const auto& f : slot.files) {
        if (f.used && f.filename == name) {
            slot.last_result = card_result::kExist;
            ctx.r[3] = static_cast<uint32_t>(card_result::kExist);
            finish_return(ctx);
            return 0;
        }
    }
    const uint32_t blocks_needed = byte_len / VirtualCardSlot::kSectorSize;
    if (blocks_needed > slot.free_blocks) {
        slot.last_result = card_result::kInsSpace;
        ctx.r[3] = static_cast<uint32_t>(card_result::kInsSpace);
        finish_return(ctx);
        return 0;
    }
    for (size_t i = 0u; i < VirtualCardSlot::kMaxFiles; ++i) {
        if (!slot.files[i].used) {
            auto& f = slot.files[i];
            f.used        = true;
            f.filename    = name;
            f.byte_length = byte_len;
            f.start_block = 5u + (VirtualCardSlot::kTotalUserBlocks - slot.free_blocks);
            f.block_count = blocks_needed;
            f.data.assign(byte_len, uint8_t{0});
            slot.free_blocks -= blocks_needed;
            if (file_info_va != 0u && mem.is_valid_range(file_info_va, 20u)) {
                // CARDFileInfo: chan (0), fileNo (4), offset (8), iBlock (12), cBlock (14)
                mem.write_u32(file_info_va + 0u, static_cast<uint32_t>(chan));
                mem.write_u32(file_info_va + 4u, static_cast<uint32_t>(i));
                mem.write_u32(file_info_va + 8u, 0u);
                mem.write_u16(file_info_va + 12u, static_cast<uint16_t>(f.start_block));
                mem.write_u16(file_info_va + 14u, static_cast<uint16_t>(f.start_block));
            }
            slot.last_result = card_result::kReady;
            ctx.r[3] = static_cast<uint32_t>(card_result::kReady);
            finish_return(ctx);
            return 0;
        }
    }
    slot.last_result = card_result::kNoEnt;
    ctx.r[3] = static_cast<uint32_t>(card_result::kNoEnt);
    finish_return(ctx);
    return 0;
}

int32_t lift_card_write_async(CardSubsystemState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem) {
    const uint32_t file_info_va = ctx.r[3];
    const uint32_t src_va       = ctx.r[4];
    const uint32_t length       = ctx.r[5];
    const uint32_t offset       = ctx.r[6];
    if (file_info_va == 0u || !mem.is_valid_range(file_info_va, 16u)) {
        ctx.r[3] = static_cast<uint32_t>(card_result::kFatal);
        finish_return(ctx);
        return -1;
    }
    const int32_t  chan    = mem.read_s32(file_info_va + 0u);
    const uint32_t file_no = mem.read_u32(file_info_va + 4u);
    if (!valid_chan(chan) || file_no >= VirtualCardSlot::kMaxFiles) {
        ctx.r[3] = static_cast<uint32_t>(card_result::kFatal);
        finish_return(ctx);
        return 0;
    }
    auto& slot = st.slots[static_cast<size_t>(chan)];
    auto& f    = slot.files[file_no];
    if (!slot.mounted || !f.used || offset + length > f.data.size() || !mem.is_valid_range(src_va, length)) {
        slot.last_result = card_result::kLimit;
        ctx.r[3] = static_cast<uint32_t>(card_result::kLimit);
        finish_return(ctx);
        return 0;
    }
    mem.read_bytes(src_va, f.data.data() + offset, length);
    ++slot.write_ops;
    slot.last_result = card_result::kReady;
    ctx.r[3] = static_cast<uint32_t>(card_result::kReady);
    finish_return(ctx);
    return 0;
}

int32_t lift_card_read_async(CardSubsystemState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem) {
    const uint32_t file_info_va = ctx.r[3];
    const uint32_t dst_va       = ctx.r[4];
    const uint32_t length       = ctx.r[5];
    const uint32_t offset       = ctx.r[6];
    if (file_info_va == 0u || !mem.is_valid_range(file_info_va, 16u)) {
        ctx.r[3] = static_cast<uint32_t>(card_result::kFatal);
        finish_return(ctx);
        return -1;
    }
    const int32_t  chan    = mem.read_s32(file_info_va + 0u);
    const uint32_t file_no = mem.read_u32(file_info_va + 4u);
    if (!valid_chan(chan) || file_no >= VirtualCardSlot::kMaxFiles) {
        ctx.r[3] = static_cast<uint32_t>(card_result::kFatal);
        finish_return(ctx);
        return 0;
    }
    auto& slot = st.slots[static_cast<size_t>(chan)];
    const auto& f = slot.files[file_no];
    if (!slot.mounted || !f.used || offset + length > f.data.size() || !mem.is_valid_range(dst_va, length)) {
        slot.last_result = card_result::kLimit;
        ctx.r[3] = static_cast<uint32_t>(card_result::kLimit);
        finish_return(ctx);
        return 0;
    }
    mem.write_bytes(dst_va, f.data.data() + offset, length);
    ++slot.read_ops;
    slot.last_result = card_result::kReady;
    ctx.r[3] = static_cast<uint32_t>(card_result::kReady);
    finish_return(ctx);
    return 0;
}

size_t register_card_subsystem_known_entries(DecompDispatchRegistry& reg) {
    size_t count = 0u;
    for (const auto& spec : kVerifiedEntries) {
        if (reg.register_known_entry_point(spec.va, spec.symbol)) {
            ++count;
        }
    }
    return count;
}

size_t register_card_subsystem_hooks(DecompDispatchRegistry& reg, bool allow_override) {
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
