#include "decompiled/vj_lift_sdk_dvd_vfs.hpp"

#include <algorithm>
#include <array>
#include <cctype>

namespace vj::decompiled {

namespace {

// Dolphin SDK DVDFileInfo offsets (Big-Endian)
//   +0x00..+0x2F: DVDCommandBlock (48 bytes), state at +0x0C
//   +0x30: uint32_t startAddr
//   +0x34: uint32_t length
//   +0x38: uint32_t callback
constexpr uint32_t kCmdOffState      = 0x0Cu;
constexpr uint32_t kCmdOffAddr       = 0x10u;
constexpr uint32_t kCmdOffLen        = 0x14u;
constexpr uint32_t kCmdOffOffset     = 0x18u;
constexpr uint32_t kCmdOffXfer       = 0x1Cu;
constexpr uint32_t kFileOffStartAddr = 0x30u;
constexpr uint32_t kFileOffLength    = 0x34u;
constexpr uint32_t kFileInfoBytes    = 0x3Cu;

inline void finish_return(vj::runtime::PPCContext& ctx) noexcept {
    ctx.pc = ctx.lr & 0xFFFFFFFCu;
}

inline DvdVfsExecContext* extract_exec(void* user_ctx) noexcept {
    if (!user_ctx) return nullptr;
    auto* exec = static_cast<DvdVfsExecContext*>(user_ctx);
    if (!exec->state || !exec->ctx || !exec->mem) return nullptr;
    return exec;
}

inline std::string normalize_fst_path(std::string p) {
    if (!p.empty() && p[0] == '/') p.erase(p.begin());
    for (char& ch : p) {
        if (ch == '\\') ch = '/';
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return p;
}

inline const VirtualFstEntry* find_by_entrynum(const DvdVfsState& st, int32_t entrynum) noexcept {
    for (const auto& e : st.fst_entries) {
        if (e.entrynum == entrynum) return &e;
    }
    return nullptr;
}

inline const VirtualFstEntry* find_by_offset(const DvdVfsState& st, uint32_t disc_offset) noexcept {
    for (const auto& e : st.fst_entries) {
        if (disc_offset >= e.disc_offset &&
            disc_offset < e.disc_offset + static_cast<uint32_t>(e.payload.size())) {
            return &e;
        }
    }
    return nullptr;
}

struct VerifiedEntrySpec {
    uint32_t         va;
    const char*      symbol;
    const char*      label;
    LiftedDispatchFn handler;
};

// --- dvdfs.o handlers ---
int32_t h_dvdfs_init(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->state->dvdfs_initialized = true;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_dvd_convert_path(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    return e ? lift_dvd_convert_path_to_entrynum(*e->state, *e->ctx, *e->mem) : -1;
}

int32_t h_dvd_fast_open(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    return e ? lift_dvd_fast_open(*e->state, *e->ctx, *e->mem) : -1;
}

int32_t h_dvd_open(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    return e ? lift_dvd_open(*e->state, *e->ctx, *e->mem) : -1;
}

int32_t h_dvd_close(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const uint32_t fi_va = e->ctx->r[3];
    if (fi_va != 0u && e->mem->is_valid_range(fi_va, kFileInfoBytes)) {
        e->mem->write_u32(fi_va + kCmdOffState, 0u);
    }
    e->ctx->r[3] = 1u;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_entry_to_path(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const int32_t  entrynum = static_cast<int32_t>(e->ctx->r[3]);
    const uint32_t dst_va   = e->ctx->r[4];
    const uint32_t maxlen   = e->ctx->r[5];
    const auto* ent = find_by_entrynum(*e->state, entrynum);
    if (!ent || dst_va == 0u || maxlen == 0u || !e->mem->is_valid_range(dst_va, maxlen)) {
        e->ctx->r[3] = 0u;
        finish_return(*e->ctx);
        return 0;
    }
    const std::string full = "/" + ent->path;
    const size_t copy_len = (full.size() < static_cast<size_t>(maxlen - 1u))
        ? full.size()
        : static_cast<size_t>(maxlen - 1u);
    e->mem->write_bytes(dst_va, full.data(), copy_len);
    e->mem->write_u8(dst_va + static_cast<uint32_t>(copy_len), 0u);
    e->ctx->r[3] = static_cast<uint32_t>(copy_len);
    finish_return(*e->ctx);
    return 0;
}

int32_t h_dvd_get_current_dir(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const uint32_t dst_va = e->ctx->r[3];
    const uint32_t maxlen = e->ctx->r[4];
    if (dst_va != 0u && maxlen > 0u && e->mem->is_valid_range(dst_va, maxlen)) {
        const size_t copy_len = (e->state->current_dir.size() < static_cast<size_t>(maxlen - 1u))
            ? e->state->current_dir.size()
            : static_cast<size_t>(maxlen - 1u);
        e->mem->write_bytes(dst_va, e->state->current_dir.data(), copy_len);
        e->mem->write_u8(dst_va + static_cast<uint32_t>(copy_len), 0u);
        e->ctx->r[3] = 1u;
    } else {
        e->ctx->r[3] = 0u;
    }
    finish_return(*e->ctx);
    return 0;
}

int32_t h_dvd_read_async_prio(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    return e ? lift_dvd_read_async_prio(*e->state, *e->ctx, *e->mem) : -1;
}

// --- dvd.o handlers ---
int32_t h_dvd_init(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->state->dvd_initialized   = true;
    e->state->dvdfs_initialized = true;
    e->state->drive_status      = 0;
    const char game_id[6] = { 'G', 'V', 'F', 'J', '0', '8' };
    e->mem->write_bytes(DvdVfsState::kDiskIdVa, game_id, 6u);
    finish_return(*e->ctx);
    return 0;
}

int32_t h_dvd_read_abs(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const uint32_t block_va = e->ctx->r[3];
    const uint32_t dst_va   = e->ctx->r[4];
    const uint32_t length   = e->ctx->r[5];
    const uint32_t offset   = e->ctx->r[6];
    const auto* ent = find_by_offset(*e->state, offset);
    if (!ent || dst_va == 0u || !e->mem->is_valid_range(dst_va, length)) {
        e->ctx->r[3] = 0u;
        finish_return(*e->ctx);
        return 0;
    }
    const uint32_t rel = offset - ent->disc_offset;
    const uint32_t avail = (rel < ent->payload.size())
        ? static_cast<uint32_t>(ent->payload.size() - rel)
        : 0u;
    const uint32_t to_copy = (length < avail) ? length : avail;
    if (to_copy > 0u) {
        e->mem->write_bytes(dst_va, ent->payload.data() + rel, to_copy);
    }
    if (block_va != 0u && e->mem->is_valid_range(block_va, 32u)) {
        e->mem->write_u32(block_va + kCmdOffState, 0u);
        e->mem->write_u32(block_va + kCmdOffAddr, dst_va);
        e->mem->write_u32(block_va + kCmdOffLen, length);
        e->mem->write_u32(block_va + kCmdOffOffset, offset);
        e->mem->write_u32(block_va + kCmdOffXfer, to_copy);
    }
    ++e->state->low_read_calls;
    e->state->total_bytes_read += to_copy;
    e->ctx->r[3] = 1u;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_dvd_get_cmd_status(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const uint32_t block_va = e->ctx->r[3];
    e->ctx->r[3] = (block_va != 0u && e->mem->is_valid_range(block_va, 16u))
        ? e->mem->read_u32(block_va + kCmdOffState)
        : 0u;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_dvd_get_drive_status(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->ctx->r[3] = static_cast<uint32_t>(e->state->drive_status);
    finish_return(*e->ctx);
    return 0;
}

int32_t h_dvd_set_auto_inval(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const bool prev = e->state->auto_invalidation;
    e->state->auto_invalidation = (e->ctx->r[3] != 0u);
    e->ctx->r[3] = prev ? 1u : 0u;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_dvd_get_current_disk_id(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->ctx->r[3] = DvdVfsState::kDiskIdVa;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_dvd_cancel_all(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    for (auto& q : e->state->waiting_queues) q.clear();
    e->ctx->r[3] = 1u;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_dvd_categorize_error(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const uint32_t code = e->ctx->r[3];
    // 0 -> no error (0), motor/cover errors -> 1, fatal -> 3
    if (code == 0u) e->ctx->r[3] = 0u;
    else if ((code & 0x00FFFFFFu) == 0x00020400u) e->ctx->r[3] = 1u;
    else e->ctx->r[3] = 3u;
    finish_return(*e->ctx);
    return 0;
}

// --- dvdlow.o handlers ---
int32_t h_dvd_low_read(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const uint32_t dst_va = e->ctx->r[3];
    const uint32_t length = e->ctx->r[4];
    const uint32_t offset = e->ctx->r[5];
    const auto* ent = find_by_offset(*e->state, offset);
    if (ent && dst_va != 0u && e->mem->is_valid_range(dst_va, length)) {
        const uint32_t rel = offset - ent->disc_offset;
        const uint32_t avail = (rel < ent->payload.size())
            ? static_cast<uint32_t>(ent->payload.size() - rel)
            : 0u;
        const uint32_t to_copy = (length < avail) ? length : avail;
        if (to_copy > 0u) {
            e->mem->write_bytes(dst_va, ent->payload.data() + rel, to_copy);
            e->state->total_bytes_read += to_copy;
        }
    }
    ++e->state->low_read_calls;
    e->ctx->r[3] = 1u;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_dvd_low_seek(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    ++e->state->low_seek_calls;
    e->ctx->r[3] = 1u;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_dvd_low_audio_buf_cfg(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->state->audio_stream_enabled = e->ctx->r[3];
    e->ctx->r[3] = 1u;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_dvd_low_set_wa_type(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->state->wa_type = e->ctx->r[3];
    finish_return(*e->ctx);
    return 0;
}

// --- dvdqueue.o handlers ---
int32_t h_dvd_clear_queue(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    for (auto& q : e->state->waiting_queues) q.clear();
    finish_return(*e->ctx);
    return 0;
}

int32_t h_dvd_push_queue(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    return e ? lift_dvd_push_waiting_queue(*e->state, *e->ctx, *e->mem) : -1;
}

int32_t h_dvd_pop_queue(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    return e ? lift_dvd_pop_waiting_queue(*e->state, *e->ctx, *e->mem) : -1;
}

int32_t h_dvd_check_queue(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    bool any = false;
    for (const auto& q : e->state->waiting_queues) {
        if (!q.empty()) { any = true; break; }
    }
    e->ctx->r[3] = any ? 1u : 0u;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_dvd_dequeue_queue(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const uint32_t block_va = e->ctx->r[3];
    bool removed = false;
    for (auto& q : e->state->waiting_queues) {
        auto it = std::find(q.begin(), q.end(), block_va);
        if (it != q.end()) {
            q.erase(it);
            removed = true;
            break;
        }
    }
    e->ctx->r[3] = removed ? 1u : 0u;
    finish_return(*e->ctx);
    return 0;
}

// --- dvderror.o / fstload.o / fileserver.o ---
int32_t h_error_code_2_num(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const uint32_t code = e->ctx->r[3];
    e->ctx->r[3] = (code == 0u) ? 0u : ((code & 0xFFu) + 1u);
    finish_return(*e->ctx);
    return 0;
}

int32_t h_dvd_store_error(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->state->last_error_code = e->ctx->r[3];
    finish_return(*e->ctx);
    return 0;
}

int32_t h_fst_load(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->state->fst_loaded = true;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_dvd_ok_noop(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->ctx->r[3] = 1u;
    finish_return(*e->ctx);
    return 0;
}

constexpr std::array<VerifiedEntrySpec, sdk_dvd_anchors::kTotalVerifiedSymbols> kVerifiedEntries = {{
    // dvdfs.o
    { sdk_dvd_anchors::kDVDFSInit,                  "__DVDFSInit",                "dvdfs::__DVDFSInit",                &h_dvdfs_init },
    { sdk_dvd_anchors::kDVDConvertPathToEntrynum,   "DVDConvertPathToEntrynum",   "dvdfs::DVDConvertPathToEntrynum",   &h_dvd_convert_path },
    { sdk_dvd_anchors::kDVDFastOpen,                "DVDFastOpen",                "dvdfs::DVDFastOpen",                &h_dvd_fast_open },
    { sdk_dvd_anchors::kDVDOpen,                    "DVDOpen",                    "dvdfs::DVDOpen",                    &h_dvd_open },
    { sdk_dvd_anchors::kDVDClose,                   "DVDClose",                   "dvdfs::DVDClose",                   &h_dvd_close },
    { sdk_dvd_anchors::kEntryToPath,                "entryToPath",                "dvdfs::entryToPath",                &h_entry_to_path },
    { sdk_dvd_anchors::kDVDGetCurrentDir,           "DVDGetCurrentDir",           "dvdfs::DVDGetCurrentDir",           &h_dvd_get_current_dir },
    { sdk_dvd_anchors::kDVDReadAsyncPrio,           "DVDReadAsyncPrio",           "dvdfs::DVDReadAsyncPrio",           &h_dvd_read_async_prio },
    // dvd.o
    { sdk_dvd_anchors::kDVDInit,                    "DVDInit",                    "dvd::DVDInit",                      &h_dvd_init },
    { sdk_dvd_anchors::kStateReadingFST,            "stateReadingFST",            "dvd::stateReadingFST",              &h_dvd_ok_noop },
    { sdk_dvd_anchors::kCbForStateReadingFST,       "cbForStateReadingFST",       "dvd::cbForStateReadingFST",         &h_dvd_ok_noop },
    { sdk_dvd_anchors::kCbForStateError,            "cbForStateError",            "dvd::cbForStateError",              &h_dvd_ok_noop },
    { sdk_dvd_anchors::kStateTimeout,               "stateTimeout",               "dvd::stateTimeout",                 &h_dvd_ok_noop },
    { sdk_dvd_anchors::kStateGettingError,          "stateGettingError",          "dvd::stateGettingError",            &h_dvd_ok_noop },
    { sdk_dvd_anchors::kCategorizeError,            "CategorizeError",            "dvd::CategorizeError",              &h_dvd_categorize_error },
    { sdk_dvd_anchors::kCbForStateGettingError,     "cbForStateGettingError",     "dvd::cbForStateGettingError",       &h_dvd_ok_noop },
    { sdk_dvd_anchors::kCbForUnrecoveredError,      "cbForUnrecoveredError",      "dvd::cbForUnrecoveredError",        &h_dvd_ok_noop },
    { sdk_dvd_anchors::kCbForUnrecoveredErrorRetry, "cbForUnrecoveredErrorRetry", "dvd::cbForUnrecoveredErrorRetry",   &h_dvd_ok_noop },
    { sdk_dvd_anchors::kStateGoToRetry,             "stateGoToRetry",             "dvd::stateGoToRetry",               &h_dvd_ok_noop },
    { sdk_dvd_anchors::kCbForStateGoToRetry,        "cbForStateGoToRetry",        "dvd::cbForStateGoToRetry",          &h_dvd_ok_noop },
    { sdk_dvd_anchors::kStateCheckID,               "stateCheckID",               "dvd::stateCheckID",                 &h_dvd_ok_noop },
    { sdk_dvd_anchors::kStateCheckID3,              "stateCheckID3",              "dvd::stateCheckID3",                &h_dvd_ok_noop },
    { sdk_dvd_anchors::kStateCheckID2a,             "stateCheckID2a",             "dvd::stateCheckID2a",               &h_dvd_ok_noop },
    { sdk_dvd_anchors::kCbForStateCheckID2a,        "cbForStateCheckID2a",        "dvd::cbForStateCheckID2a",          &h_dvd_ok_noop },
    { sdk_dvd_anchors::kStateCheckID2,              "stateCheckID2",              "dvd::stateCheckID2",                &h_dvd_ok_noop },
    { sdk_dvd_anchors::kCbForStateCheckID1,         "cbForStateCheckID1",         "dvd::cbForStateCheckID1",           &h_dvd_ok_noop },
    { sdk_dvd_anchors::kCbForStateCheckID2,         "cbForStateCheckID2",         "dvd::cbForStateCheckID2",           &h_dvd_ok_noop },
    { sdk_dvd_anchors::kCbForStateCheckID3,         "cbForStateCheckID3",         "dvd::cbForStateCheckID3",           &h_dvd_ok_noop },
    { sdk_dvd_anchors::kDVDAlarmHandler,            "AlarmHandler",               "dvd::AlarmHandler",                 &h_dvd_ok_noop },
    { sdk_dvd_anchors::kStateCoverClosed,           "stateCoverClosed",           "dvd::stateCoverClosed",             &h_dvd_ok_noop },
    { sdk_dvd_anchors::kStateCoverClosedCMD,        "stateCoverClosed_CMD",       "dvd::stateCoverClosed_CMD",         &h_dvd_ok_noop },
    { sdk_dvd_anchors::kCbForStateCoverClosed,      "cbForStateCoverClosed",      "dvd::cbForStateCoverClosed",        &h_dvd_ok_noop },
    { sdk_dvd_anchors::kStateMotorStopped,          "stateMotorStopped",          "dvd::stateMotorStopped",            &h_dvd_ok_noop },
    { sdk_dvd_anchors::kCbForStateMotorStopped,     "cbForStateMotorStopped",     "dvd::cbForStateMotorStopped",       &h_dvd_ok_noop },
    { sdk_dvd_anchors::kStateReady,                 "stateReady",                 "dvd::stateReady",                   &h_dvd_ok_noop },
    { sdk_dvd_anchors::kDVDReadAbsAsyncPrio,        "DVDReadAbsAsyncPrio",        "dvd::DVDReadAbsAsyncPrio",          &h_dvd_read_abs },
    { sdk_dvd_anchors::kDVDReadAbsAsyncForBS,       "DVDReadAbsAsyncForBS",       "dvd::DVDReadAbsAsyncForBS",         &h_dvd_read_abs },
    { sdk_dvd_anchors::kDVDReadDiskID,              "DVDReadDiskID",              "dvd::DVDReadDiskID",                &h_dvd_ok_noop },
    { sdk_dvd_anchors::kDVDCancelStreamAsync,       "DVDCancelStreamAsync",       "dvd::DVDCancelStreamAsync",         &h_dvd_ok_noop },
    { sdk_dvd_anchors::kDVDInquiryAsync,            "DVDInquiryAsync",            "dvd::DVDInquiryAsync",              &h_dvd_ok_noop },
    { sdk_dvd_anchors::kDVDReset,                   "DVDReset",                   "dvd::DVDReset",                     &h_dvd_ok_noop },
    { sdk_dvd_anchors::kDVDGetCommandBlockStatus,   "DVDGetCommandBlockStatus",   "dvd::DVDGetCommandBlockStatus",     &h_dvd_get_cmd_status },
    { sdk_dvd_anchors::kDVDGetDriveStatus,          "DVDGetDriveStatus",          "dvd::DVDGetDriveStatus",            &h_dvd_get_drive_status },
    { sdk_dvd_anchors::kDVDSetAutoInvalidation,     "DVDSetAutoInvalidation",     "dvd::DVDSetAutoInvalidation",       &h_dvd_set_auto_inval },
    { sdk_dvd_anchors::kDVDResume,                  "DVDResume",                  "dvd::DVDResume",                    &h_dvd_ok_noop },
    { sdk_dvd_anchors::kDVDCancel,                  "DVDCancel",                  "dvd::DVDCancel",                    &h_dvd_ok_noop },
    { sdk_dvd_anchors::kDVDCancelAllAsync,          "DVDCancelAllAsync",          "dvd::DVDCancelAllAsync",            &h_dvd_cancel_all },
    { sdk_dvd_anchors::kDVDGetCurrentDiskID,        "DVDGetCurrentDiskID",        "dvd::DVDGetCurrentDiskID",          &h_dvd_get_current_disk_id },
    { sdk_dvd_anchors::kDVDPrepareResetAsync,       "__DVDPrepareResetAsync",     "dvd::__DVDPrepareResetAsync",       &h_dvd_ok_noop },
    // dvdlow.o
    { sdk_dvd_anchors::kDVDInterruptHandler,        "__DVDInterruptHandler",      "dvdlow::__DVDInterruptHandler",     &h_dvd_ok_noop },
    { sdk_dvd_anchors::kDVDLowAlarmHandler,         "AlarmHandler",               "dvdlow::AlarmHandler",              &h_dvd_ok_noop },
    { sdk_dvd_anchors::kDVDLowAlarmTimeout,         "AlarmHandlerForTimeout",     "dvdlow::AlarmHandlerForTimeout",    &h_dvd_ok_noop },
    { sdk_dvd_anchors::kDVDLowReadInternal,         "Read",                       "dvdlow::Read",                      &h_dvd_low_read },
    { sdk_dvd_anchors::kSeekTwiceBeforeRead,        "SeekTwiceBeforeRead",        "dvdlow::SeekTwiceBeforeRead",       &h_dvd_low_seek },
    { sdk_dvd_anchors::kDVDLowRead,                 "DVDLowRead",                 "dvdlow::DVDLowRead",                &h_dvd_low_read },
    { sdk_dvd_anchors::kDVDLowSeek,                 "DVDLowSeek",                 "dvdlow::DVDLowSeek",                &h_dvd_low_seek },
    { sdk_dvd_anchors::kDVDLowWaitCoverClose,       "DVDLowWaitCoverClose",       "dvdlow::DVDLowWaitCoverClose",      &h_dvd_ok_noop },
    { sdk_dvd_anchors::kDVDLowReadDiskID,           "DVDLowReadDiskID",           "dvdlow::DVDLowReadDiskID",          &h_dvd_ok_noop },
    { sdk_dvd_anchors::kDVDLowStopMotor,            "DVDLowStopMotor",            "dvdlow::DVDLowStopMotor",           &h_dvd_ok_noop },
    { sdk_dvd_anchors::kDVDLowRequestError,         "DVDLowRequestError",         "dvdlow::DVDLowRequestError",        &h_dvd_ok_noop },
    { sdk_dvd_anchors::kDVDLowInquiry,              "DVDLowInquiry",              "dvdlow::DVDLowInquiry",             &h_dvd_ok_noop },
    { sdk_dvd_anchors::kDVDLowAudioStream,          "DVDLowAudioStream",          "dvdlow::DVDLowAudioStream",         &h_dvd_ok_noop },
    { sdk_dvd_anchors::kDVDLowRequestAudioStatus,   "DVDLowRequestAudioStatus",   "dvdlow::DVDLowRequestAudioStatus",  &h_dvd_ok_noop },
    { sdk_dvd_anchors::kDVDLowAudioBufferConfig,    "DVDLowAudioBufferConfig",    "dvdlow::DVDLowAudioBufferConfig",   &h_dvd_low_audio_buf_cfg },
    { sdk_dvd_anchors::kDVDLowReset,                "DVDLowReset",                "dvdlow::DVDLowReset",               &h_dvd_ok_noop },
    { sdk_dvd_anchors::kDVDLowBreak,                "DVDLowBreak",                "dvdlow::DVDLowBreak",               &h_dvd_ok_noop },
    { sdk_dvd_anchors::kDVDLowClearCallback,        "DVDLowClearCallback",        "dvdlow::DVDLowClearCallback",       &h_dvd_ok_noop },
    { sdk_dvd_anchors::kDVDLowSetWAType,            "__DVDLowSetWAType",          "dvdlow::__DVDLowSetWAType",         &h_dvd_low_set_wa_type },
    // dvdqueue.o
    { sdk_dvd_anchors::kDVDClearWaitingQueue,       "__DVDClearWaitingQueue",     "dvdqueue::__DVDClearWaitingQueue",  &h_dvd_clear_queue },
    { sdk_dvd_anchors::kDVDPushWaitingQueue,        "__DVDPushWaitingQueue",      "dvdqueue::__DVDPushWaitingQueue",   &h_dvd_push_queue },
    { sdk_dvd_anchors::kDVDPopWaitingQueue,         "__DVDPopWaitingQueue",       "dvdqueue::__DVDPopWaitingQueue",    &h_dvd_pop_queue },
    { sdk_dvd_anchors::kDVDCheckWaitingQueue,       "__DVDCheckWaitingQueue",     "dvdqueue::__DVDCheckWaitingQueue",  &h_dvd_check_queue },
    { sdk_dvd_anchors::kDVDDequeueWaitingQueue,     "__DVDDequeueWaitingQueue",   "dvdqueue::__DVDDequeueWaitingQueue",&h_dvd_dequeue_queue },
    // dvderror.o
    { sdk_dvd_anchors::kErrorCode2Num,              "ErrorCode2Num",              "dvderror::ErrorCode2Num",           &h_error_code_2_num },
    { sdk_dvd_anchors::kDVDStoreErrorCode,          "__DVDStoreErrorCode",        "dvderror::__DVDStoreErrorCode",     &h_dvd_store_error },
    // fstload.o
    { sdk_dvd_anchors::kFstLoadCallback,            "cb",                         "fstload::cb",                       &h_dvd_ok_noop },
    { sdk_dvd_anchors::kFstLoad,                    "__fstLoad",                  "fstload::__fstLoad",                &h_fst_load },
    // fileserver.o
    { sdk_dvd_anchors::kFileServerEntry,            ".",                          "fileserver::entry",                 &h_dvd_ok_noop }
}};

} // namespace

void DvdVfsState::reset() noexcept {
    *this = DvdVfsState{};
}

int32_t DvdVfsState::add_virtual_file(std::string path, uint32_t disc_offset, std::vector<uint8_t> payload) {
    const int32_t id = static_cast<int32_t>(fst_entries.size()) + 1;
    VirtualFstEntry e{};
    e.entrynum    = id;
    e.path        = normalize_fst_path(std::move(path));
    e.disc_offset = disc_offset;
    e.payload     = std::move(payload);
    fst_entries.push_back(std::move(e));
    return id;
}

int32_t lift_dvd_convert_path_to_entrynum(DvdVfsState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem) {
    const uint32_t path_va = ctx.r[3];
    if (path_va == 0u) {
        ctx.r[3] = 0xFFFFFFFFu;
        finish_return(ctx);
        return 0;
    }
    const std::string query = normalize_fst_path(mem.read_cstring(path_va, 256u));
    for (const auto& e : st.fst_entries) {
        if (e.path == query) {
            ctx.r[3] = static_cast<uint32_t>(e.entrynum);
            finish_return(ctx);
            return 0;
        }
    }
    ctx.r[3] = 0xFFFFFFFFu;
    finish_return(ctx);
    return 0;
}

int32_t lift_dvd_fast_open(DvdVfsState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem) {
    const int32_t  entrynum = static_cast<int32_t>(ctx.r[3]);
    const uint32_t fi_va    = ctx.r[4];
    const auto* ent = find_by_entrynum(st, entrynum);
    if (!ent || fi_va == 0u || !mem.is_valid_range(fi_va, kFileInfoBytes)) {
        ctx.r[3] = 0u;
        finish_return(ctx);
        return 0;
    }
    mem.zero_range(fi_va, kFileInfoBytes);
    mem.write_u32(fi_va + kCmdOffState, 0u);
    mem.write_u32(fi_va + kFileOffStartAddr, ent->disc_offset);
    mem.write_u32(fi_va + kFileOffLength, static_cast<uint32_t>(ent->payload.size()));
    ctx.r[3] = 1u;
    finish_return(ctx);
    return 0;
}

int32_t lift_dvd_open(DvdVfsState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem) {
    const uint32_t path_va = ctx.r[3];
    const uint32_t fi_va   = ctx.r[4];
    if (path_va == 0u || fi_va == 0u || !mem.is_valid_range(fi_va, kFileInfoBytes)) {
        ctx.r[3] = 0u;
        finish_return(ctx);
        return 0;
    }
    const std::string query = normalize_fst_path(mem.read_cstring(path_va, 256u));
    for (const auto& e : st.fst_entries) {
        if (e.path == query) {
            mem.zero_range(fi_va, kFileInfoBytes);
            mem.write_u32(fi_va + kCmdOffState, 0u);
            mem.write_u32(fi_va + kFileOffStartAddr, e.disc_offset);
            mem.write_u32(fi_va + kFileOffLength, static_cast<uint32_t>(e.payload.size()));
            ctx.r[3] = 1u;
            finish_return(ctx);
            return 0;
        }
    }
    ctx.r[3] = 0u;
    finish_return(ctx);
    return 0;
}

int32_t lift_dvd_read_async_prio(DvdVfsState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem) {
    const uint32_t fi_va  = ctx.r[3];
    const uint32_t dst_va = ctx.r[4];
    const uint32_t length = ctx.r[5];
    const uint32_t offset = ctx.r[6];
    if (fi_va == 0u || dst_va == 0u || !mem.is_valid_range(fi_va, kFileInfoBytes) || !mem.is_valid_range(dst_va, length)) {
        ctx.r[3] = 0u;
        finish_return(ctx);
        return 0;
    }
    const uint32_t start_addr = mem.read_u32(fi_va + kFileOffStartAddr);
    const auto* ent = find_by_offset(st, start_addr + offset);
    if (!ent) {
        ctx.r[3] = 0u;
        finish_return(ctx);
        return 0;
    }
    const uint32_t rel = (start_addr + offset) - ent->disc_offset;
    const uint32_t avail = (rel < ent->payload.size())
        ? static_cast<uint32_t>(ent->payload.size() - rel)
        : 0u;
    const uint32_t to_copy = (length < avail) ? length : avail;
    if (to_copy > 0u) {
        mem.write_bytes(dst_va, ent->payload.data() + rel, to_copy);
    }
    mem.write_u32(fi_va + kCmdOffState, 0u); // DVD_STATE_END
    mem.write_u32(fi_va + kCmdOffAddr, dst_va);
    mem.write_u32(fi_va + kCmdOffLen, length);
    mem.write_u32(fi_va + kCmdOffOffset, start_addr + offset);
    mem.write_u32(fi_va + kCmdOffXfer, to_copy);
    ++st.low_read_calls;
    st.total_bytes_read += to_copy;
    ctx.r[3] = 1u;
    finish_return(ctx);
    return 0;
}

int32_t lift_dvd_push_waiting_queue(DvdVfsState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory&) {
    const uint32_t prio     = ctx.r[3];
    const uint32_t block_va = ctx.r[4];
    if (prio >= DvdVfsState::kQueuePriorities || block_va == 0u) {
        ctx.r[3] = 0u;
        finish_return(ctx);
        return 0;
    }
    st.waiting_queues[prio].push_back(block_va);
    ctx.r[3] = 1u;
    finish_return(ctx);
    return 0;
}

int32_t lift_dvd_pop_waiting_queue(DvdVfsState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory&) {
    for (size_t prio = 0u; prio < DvdVfsState::kQueuePriorities; ++prio) {
        if (!st.waiting_queues[prio].empty()) {
            const uint32_t front = st.waiting_queues[prio].front();
            st.waiting_queues[prio].pop_front();
            ctx.r[3] = front;
            finish_return(ctx);
            return 0;
        }
    }
    ctx.r[3] = 0u;
    finish_return(ctx);
    return 0;
}

size_t register_dvd_vfs_known_entries(DecompDispatchRegistry& reg) {
    size_t count = 0u;
    for (const auto& spec : kVerifiedEntries) {
        if (reg.register_known_entry_point(spec.va, spec.symbol)) {
            ++count;
        }
    }
    return count;
}

size_t register_dvd_vfs_hooks(DecompDispatchRegistry& reg, bool allow_override) {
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
