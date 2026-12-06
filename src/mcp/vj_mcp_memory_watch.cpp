#include "vj_mcp_memory_watch.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <iomanip>
#include <sstream>

namespace vj::mcp {

bool VjMcpMemoryWatch::try_mem1_offset(uint32_t vaddr, uint32_t& out_offset) noexcept {
    if (vaddr >= mem_anchors::kMem1CachedBase &&
        (vaddr - mem_anchors::kMem1CachedBase) < mem_anchors::kMem1SizeBytes) {
        out_offset = vaddr - mem_anchors::kMem1CachedBase;
        return true;
    }
    if (vaddr >= mem_anchors::kMem1UncachedBase &&
        (vaddr - mem_anchors::kMem1UncachedBase) < mem_anchors::kMem1SizeBytes) {
        out_offset = vaddr - mem_anchors::kMem1UncachedBase;
        return true;
    }
    return false;
}

bool VjMcpMemoryWatch::is_valid_mem1_range(uint32_t vaddr, uint32_t length) noexcept {
    if (length == 0u || length > mem_anchors::kMem1SizeBytes) {
        return false;
    }
    uint32_t offset = 0u;
    if (!try_mem1_offset(vaddr, offset)) {
        return false;
    }
    return offset <= (mem_anchors::kMem1SizeBytes - length);
}

bool VjMcpMemoryWatch::is_safe_freeze_range(uint32_t vaddr, uint32_t length) noexcept {
    if (!is_valid_mem1_range(vaddr, length)) {
        return false;
    }
    uint32_t offset = 0u;
    if (!try_mem1_offset(vaddr, offset)) {
        return false;
    }
    if (offset < mem_anchors::kMem1SafeLowFloor) {
        return false;
    }
    // Require natural alignment for 16-bit and 32-bit freeze writes.
    if ((length == 2u && (offset & 1u) != 0u) ||
        (length == 4u && (offset & 3u) != 0u)) {
        return false;
    }
    return true;
}

uint16_t VjMcpMemoryWatch::decode_be_u16(const uint8_t* ptr) noexcept {
    return static_cast<uint16_t>(
        (static_cast<uint16_t>(ptr[0]) << 8u) |
        static_cast<uint16_t>(ptr[1])
    );
}

uint32_t VjMcpMemoryWatch::decode_be_u32(const uint8_t* ptr) noexcept {
    return (static_cast<uint32_t>(ptr[0]) << 24u) |
           (static_cast<uint32_t>(ptr[1]) << 16u) |
           (static_cast<uint32_t>(ptr[2]) << 8u)  |
           static_cast<uint32_t>(ptr[3]);
}

float VjMcpMemoryWatch::decode_be_f32(const uint8_t* ptr) noexcept {
    const uint32_t raw = decode_be_u32(ptr);
    return std::bit_cast<float>(raw);
}

void VjMcpMemoryWatch::encode_be_value(FreezeWidth width, uint32_t value, uint8_t* out_buf) noexcept {
    switch (width) {
    case FreezeWidth::U8:
        out_buf[0] = static_cast<uint8_t>(value & 0xFFu);
        break;
    case FreezeWidth::U16:
        out_buf[0] = static_cast<uint8_t>((value >> 8u) & 0xFFu);
        out_buf[1] = static_cast<uint8_t>(value & 0xFFu);
        break;
    case FreezeWidth::U32:
        out_buf[0] = static_cast<uint8_t>((value >> 24u) & 0xFFu);
        out_buf[1] = static_cast<uint8_t>((value >> 16u) & 0xFFu);
        out_buf[2] = static_cast<uint8_t>((value >> 8u) & 0xFFu);
        out_buf[3] = static_cast<uint8_t>(value & 0xFFu);
        break;
    }
}

bool VjMcpMemoryWatch::access_matches(WatchAccessKind watch_kind, WatchAccessKind event_kind) noexcept {
    const uint8_t w = static_cast<uint8_t>(watch_kind);
    const uint8_t e = static_cast<uint8_t>(event_kind);
    return (w & e) != 0u;
}

bool VjMcpMemoryWatch::ranges_overlap(uint32_t a_off, uint32_t a_len, uint32_t b_off, uint32_t b_len) noexcept {
    const uint64_t a_end = static_cast<uint64_t>(a_off) + static_cast<uint64_t>(a_len);
    const uint64_t b_end = static_cast<uint64_t>(b_off) + static_cast<uint64_t>(b_len);
    return static_cast<uint64_t>(a_off) < b_end && static_cast<uint64_t>(b_off) < a_end;
}

uint32_t VjMcpMemoryWatch::add_watchpoint(
    uint32_t vaddr,
    uint32_t size_bytes,
    WatchAccessKind access,
    const std::string& label,
    std::string& out_err,
    bool only_on_value_change,
    std::optional<uint32_t> match_value
) {
    out_err.clear();
    if (watchpoints_.size() >= kMaxWatchpoints) {
        out_err = "watchpoint capacity reached";
        return 0u;
    }
    if (size_bytes == 0u || size_bytes > kMaxWatchRangeSize) {
        out_err = "watchpoint size_bytes out of allowed range [1, 4096]";
        return 0u;
    }
    if (!is_valid_mem1_range(vaddr, size_bytes)) {
        out_err = "watchpoint address range is outside MEM1";
        return 0u;
    }

    WatchpointEntry entry;
    entry.id                   = next_watchpoint_id_++;
    entry.vaddr                = vaddr;
    entry.size_bytes           = size_bytes;
    entry.access               = access;
    entry.enabled              = true;
    entry.only_on_value_change = only_on_value_change;
    entry.match_value          = match_value;
    entry.hit_count            = 0ull;
    entry.label                = label;
    watchpoints_.push_back(std::move(entry));
    return watchpoints_.back().id;
}

bool VjMcpMemoryWatch::remove_watchpoint(uint32_t id) {
    const auto it = std::find_if(
        watchpoints_.begin(), watchpoints_.end(),
        [id](const WatchpointEntry& wp) { return wp.id == id; }
    );
    if (it == watchpoints_.end()) {
        return false;
    }
    watchpoints_.erase(it);
    return true;
}

bool VjMcpMemoryWatch::set_watchpoint_enabled(uint32_t id, bool enabled) {
    for (auto& wp : watchpoints_) {
        if (wp.id == id) {
            wp.enabled = enabled;
            return true;
        }
    }
    return false;
}

void VjMcpMemoryWatch::clear_watchpoints() {
    watchpoints_.clear();
}

uint32_t VjMcpMemoryWatch::notify_memory_access(
    uint32_t access_vaddr,
    uint32_t access_size,
    WatchAccessKind access_kind,
    uint32_t old_value,
    uint32_t new_value,
    uint32_t pc,
    uint32_t frame_index
) {
    if (access_size == 0u || watchpoints_.empty()) {
        return 0u;
    }
    uint32_t access_off = 0u;
    if (!is_valid_mem1_range(access_vaddr, access_size) || !try_mem1_offset(access_vaddr, access_off)) {
        return 0u;
    }

    uint32_t triggered = 0u;
    for (auto& wp : watchpoints_) {
        if (!wp.enabled || !access_matches(wp.access, access_kind)) {
            continue;
        }
        uint32_t wp_off = 0u;
        if (!try_mem1_offset(wp.vaddr, wp_off)) {
            continue;
        }
        if (!ranges_overlap(wp_off, wp.size_bytes, access_off, access_size)) {
            continue;
        }
        if (wp.only_on_value_change && old_value == new_value) {
            continue;
        }
        if (wp.match_value.has_value() && new_value != *wp.match_value) {
            continue;
        }

        ++wp.hit_count;
        ++triggered;

        WatchHitEvent hit;
        hit.watchpoint_id = wp.id;
        hit.access_vaddr  = access_vaddr;
        hit.access_size   = access_size;
        hit.access_kind   = access_kind;
        hit.pc            = pc;
        hit.frame_index   = frame_index;
        hit.old_value     = old_value;
        hit.new_value     = new_value;
        hit.label         = wp.label;

        if (hit_history_.size() >= kMaxHitHistory) {
            hit_history_.erase(hit_history_.begin());
        }
        hit_history_.push_back(std::move(hit));
    }
    return triggered;
}

uint32_t VjMcpMemoryWatch::add_freeze(
    uint32_t vaddr,
    FreezeWidth width,
    uint32_t value,
    const std::string& label,
    std::string& out_err
) {
    out_err.clear();
    if (freezes_.size() >= kMaxFreezeEntries) {
        out_err = "freeze entry capacity reached";
        return 0u;
    }
    const uint32_t len = static_cast<uint32_t>(width);
    if (len != 1u && len != 2u && len != 4u) {
        out_err = "invalid freeze width";
        return 0u;
    }
    if (!is_safe_freeze_range(vaddr, len)) {
        out_err = "freeze target is outside safe aligned MEM1 range [0x3100, 24 MiB)";
        return 0u;
    }

    uint32_t masked_value = value;
    if (width == FreezeWidth::U8) {
        masked_value &= 0xFFu;
    } else if (width == FreezeWidth::U16) {
        masked_value &= 0xFFFFu;
    }

    FreezeEntry entry;
    entry.id          = next_freeze_id_++;
    entry.vaddr       = vaddr;
    entry.width       = width;
    entry.value       = masked_value;
    entry.enabled     = true;
    entry.apply_count = 0ull;
    entry.label       = label;
    freezes_.push_back(std::move(entry));
    return freezes_.back().id;
}

bool VjMcpMemoryWatch::remove_freeze(uint32_t id) {
    const auto it = std::find_if(
        freezes_.begin(), freezes_.end(),
        [id](const FreezeEntry& f) { return f.id == id; }
    );
    if (it == freezes_.end()) {
        return false;
    }
    freezes_.erase(it);
    return true;
}

bool VjMcpMemoryWatch::set_freeze_enabled(uint32_t id, bool enabled) {
    for (auto& f : freezes_) {
        if (f.id == id) {
            f.enabled = enabled;
            return true;
        }
    }
    return false;
}

bool VjMcpMemoryWatch::update_freeze_value(uint32_t id, uint32_t new_value) {
    for (auto& f : freezes_) {
        if (f.id == id) {
            if (f.width == FreezeWidth::U8) {
                f.value = new_value & 0xFFu;
            } else if (f.width == FreezeWidth::U16) {
                f.value = new_value & 0xFFFFu;
            } else {
                f.value = new_value;
            }
            return true;
        }
    }
    return false;
}

void VjMcpMemoryWatch::clear_freezes() {
    freezes_.clear();
}

FreezeApplyReport VjMcpMemoryWatch::apply_freezes(const MemWriteCallback& writer) {
    FreezeApplyReport report;
    if (!freeze_master_enabled_) {
        report.skipped_count = static_cast<uint32_t>(freezes_.size());
        return report;
    }
    if (!writer) {
        report.failed_count = static_cast<uint32_t>(freezes_.size());
        report.errors.emplace_back("memory write callback is null");
        return report;
    }

    for (auto& f : freezes_) {
        if (!f.enabled) {
            ++report.skipped_count;
            continue;
        }
        const uint32_t len = static_cast<uint32_t>(f.width);
        if (!is_safe_freeze_range(f.vaddr, len)) {
            ++report.failed_count;
            report.errors.push_back("unsafe freeze address " + hex_u32(f.vaddr));
            continue;
        }

        uint8_t buf[4]{};
        encode_be_value(f.width, f.value, buf);
        std::string err;
        if (!writer(f.vaddr, buf, len, err)) {
            ++report.failed_count;
            report.errors.push_back(
                "freeze id=" + std::to_string(f.id) + " write failed: " + (err.empty() ? "unknown" : err)
            );
            continue;
        }
        ++f.apply_count;
        ++report.applied_count;
    }
    return report;
}

bool VjMcpMemoryWatch::diff_be_ranges(
    uint32_t base_vaddr,
    const std::vector<uint8_t>& before,
    const std::vector<uint8_t>& after,
    RangeDiffResult& out_diff,
    std::string& out_err
) {
    out_diff = RangeDiffResult{};
    out_err.clear();

    if (before.size() != after.size()) {
        out_err = "snapshot buffer sizes do not match";
        return false;
    }
    if (before.empty() || before.size() > kMaxSnapshotBytes) {
        out_err = "snapshot buffer length out of allowed range [1, 65536]";
        return false;
    }
    const uint32_t len = static_cast<uint32_t>(before.size());
    if (!is_valid_mem1_range(base_vaddr, len)) {
        out_err = "diff base_vaddr + length is outside MEM1";
        return false;
    }

    out_diff.base_vaddr     = base_vaddr;
    out_diff.bytes_compared = len;

    // 1) Coalesced contiguous byte-diff runs
    uint32_t i = 0u;
    while (i < len) {
        if (before[i] == after[i]) {
            ++i;
            continue;
        }
        const uint32_t start = i;
        while (i < len && before[i] != after[i]) {
            ++i;
        }
        ByteDiffRun run;
        run.offset = start;
        run.vaddr  = base_vaddr + start;
        run.before_bytes.assign(before.begin() + static_cast<std::ptrdiff_t>(start),
                                before.begin() + static_cast<std::ptrdiff_t>(i));
        run.after_bytes.assign(after.begin() + static_cast<std::ptrdiff_t>(start),
                               after.begin() + static_cast<std::ptrdiff_t>(i));
        out_diff.changed_byte_count += static_cast<uint32_t>(i - start);
        out_diff.byte_runs.push_back(std::move(run));
    }

    // 2) Aligned 32-bit big-endian word diffs (starting at first 4-byte aligned offset)
    const uint32_t align_pad = (4u - (base_vaddr & 3u)) & 3u;
    for (uint32_t off = align_pad; off + 4u <= len; off += 4u) {
        const uint32_t w_before = decode_be_u32(before.data() + off);
        const uint32_t w_after  = decode_be_u32(after.data() + off);
        if (w_before != w_after) {
            WordDiffEntry wd;
            wd.offset       = off;
            wd.vaddr        = base_vaddr + off;
            wd.before_u32   = w_before;
            wd.after_u32    = w_after;
            wd.xor_mask     = w_before ^ w_after;
            wd.signed_delta = static_cast<int64_t>(w_after) - static_cast<int64_t>(w_before);
            out_diff.word_diffs.push_back(wd);
            ++out_diff.changed_word_count;
        }
    }
    return true;
}

bool VjMcpMemoryWatch::capture_snapshot(
    const std::string& name,
    uint32_t base_vaddr,
    uint32_t length,
    uint32_t frame_index,
    const MemReadCallback& reader,
    std::string& out_err
) {
    out_err.clear();
    if (name.empty()) {
        out_err = "snapshot name cannot be empty";
        return false;
    }
    if (!reader) {
        out_err = "memory read callback is null";
        return false;
    }
    if (length == 0u || length > kMaxSnapshotBytes) {
        out_err = "snapshot length out of allowed range [1, 65536]";
        return false;
    }
    if (!is_valid_mem1_range(base_vaddr, length)) {
        out_err = "snapshot range is outside MEM1";
        return false;
    }

    std::vector<uint8_t> buf;
    if (!reader(base_vaddr, length, buf, out_err)) {
        if (out_err.empty()) {
            out_err = "memory reader failed while capturing snapshot";
        }
        return false;
    }
    if (buf.size() != length) {
        out_err = "memory reader returned unexpected byte count";
        return false;
    }

    for (auto& snap : snapshots_) {
        if (snap.name == name) {
            snap.base_vaddr  = base_vaddr;
            snap.frame_index = frame_index;
            snap.bytes       = std::move(buf);
            return true;
        }
    }

    MemorySnapshot snap;
    snap.name        = name;
    snap.base_vaddr  = base_vaddr;
    snap.frame_index = frame_index;
    snap.bytes       = std::move(buf);
    snapshots_.push_back(std::move(snap));
    return true;
}

bool VjMcpMemoryWatch::remove_snapshot(const std::string& name) {
    const auto it = std::find_if(
        snapshots_.begin(), snapshots_.end(),
        [&name](const MemorySnapshot& s) { return s.name == name; }
    );
    if (it == snapshots_.end()) {
        return false;
    }
    snapshots_.erase(it);
    return true;
}

const MemorySnapshot* VjMcpMemoryWatch::find_snapshot(const std::string& name) const noexcept {
    for (const auto& snap : snapshots_) {
        if (snap.name == name) {
            return &snap;
        }
    }
    return nullptr;
}

bool VjMcpMemoryWatch::diff_snapshots(
    const std::string& before_name,
    const std::string& after_name,
    RangeDiffResult& out_diff,
    std::string& out_err
) const {
    const MemorySnapshot* before = find_snapshot(before_name);
    const MemorySnapshot* after  = find_snapshot(after_name);
    if (before == nullptr || after == nullptr) {
        out_err = "one or both snapshot names not found";
        return false;
    }
    if (before->base_vaddr != after->base_vaddr) {
        out_err = "snapshot base addresses do not match";
        return false;
    }
    return diff_be_ranges(before->base_vaddr, before->bytes, after->bytes, out_diff, out_err);
}

bool VjMcpMemoryWatch::diff_snapshot_against_live(
    const std::string& before_name,
    const MemReadCallback& reader,
    RangeDiffResult& out_diff,
    std::string& out_err
) const {
    const MemorySnapshot* before = find_snapshot(before_name);
    if (before == nullptr) {
        out_err = "snapshot not found: " + before_name;
        return false;
    }
    if (!reader) {
        out_err = "memory read callback is null";
        return false;
    }
    const uint32_t len = static_cast<uint32_t>(before->bytes.size());
    std::vector<uint8_t> live_bytes;
    if (!reader(before->base_vaddr, len, live_bytes, out_err)) {
        if (out_err.empty()) {
            out_err = "memory reader failed during live diff";
        }
        return false;
    }
    return diff_be_ranges(before->base_vaddr, before->bytes, live_bytes, out_diff, out_err);
}

bool VjMcpMemoryWatch::read_be_u32_cb(
    const MemReadCallback& reader,
    uint32_t vaddr,
    uint32_t& out_val,
    std::string& out_err
) {
    if (!is_valid_mem1_range(vaddr, 4u)) {
        out_err = "u32 read outside MEM1: " + hex_u32(vaddr);
        return false;
    }
    std::vector<uint8_t> buf;
    if (!reader(vaddr, 4u, buf, out_err)) {
        if (out_err.empty()) {
            out_err = "reader failed at " + hex_u32(vaddr);
        }
        return false;
    }
    if (buf.size() != 4u) {
        out_err = "reader returned wrong byte count for u32 at " + hex_u32(vaddr);
        return false;
    }
    out_val = decode_be_u32(buf.data());
    return true;
}

bool VjMcpMemoryWatch::read_be_f32_cb(
    const MemReadCallback& reader,
    uint32_t vaddr,
    float& out_val,
    std::string& out_err
) {
    uint32_t raw = 0u;
    if (!read_be_u32_cb(reader, vaddr, raw, out_err)) {
        return false;
    }
    out_val = std::bit_cast<float>(raw);
    return true;
}

bool VjMcpMemoryWatch::read_be_u8_cb(
    const MemReadCallback& reader,
    uint32_t vaddr,
    uint8_t& out_val,
    std::string& out_err
) {
    if (!is_valid_mem1_range(vaddr, 1u)) {
        out_err = "u8 read outside MEM1: " + hex_u32(vaddr);
        return false;
    }
    std::vector<uint8_t> buf;
    if (!reader(vaddr, 1u, buf, out_err)) {
        if (out_err.empty()) {
            out_err = "reader failed at " + hex_u32(vaddr);
        }
        return false;
    }
    if (buf.size() != 1u) {
        out_err = "reader returned wrong byte count for u8 at " + hex_u32(vaddr);
        return false;
    }
    out_val = buf[0];
    return true;
}

bool VjMcpMemoryWatch::decode_g_sys_at(
    uint32_t g_sys_base_vaddr,
    const MemReadCallback& reader,
    DecodedGSys& out_sys,
    std::string& out_err
) {
    out_sys = DecodedGSys{};
    out_err.clear();

    if (!reader) {
        out_err = "memory read callback is null";
        return false;
    }
    if (!is_valid_mem1_range(g_sys_base_vaddr, mem_anchors::kGSysMinRequiredSpan)) {
        out_err = "g_sys base address + struct span is outside MEM1";
        return false;
    }

    out_sys.base_vaddr = g_sys_base_vaddr;

    // Read contiguous viewport + frame + XFB + retrace + unlock block (+0xA4..+0xD8 = 52 bytes)
    std::vector<uint8_t> head_block;
    constexpr uint32_t kHeadStart = mem_anchors::kGSysOffViewportX;
    constexpr uint32_t kHeadLen   = (mem_anchors::kGSysOffDifficultyUnlocks + 4u) - kHeadStart;
    if (!reader(g_sys_base_vaddr + kHeadStart, kHeadLen, head_block, out_err)) {
        if (out_err.empty()) {
            out_err = "failed reading g_sys header block";
        }
        return false;
    }
    if (head_block.size() != kHeadLen) {
        out_err = "unexpected byte count reading g_sys header block";
        return false;
    }

    auto read_head_u32 = [&head_block](uint32_t field_off) noexcept -> uint32_t {
        return decode_be_u32(head_block.data() + (field_off - kHeadStart));
    };

    out_sys.viewport_x              = read_head_u32(mem_anchors::kGSysOffViewportX);
    out_sys.viewport_y              = read_head_u32(mem_anchors::kGSysOffViewportY);
    out_sys.viewport_w              = read_head_u32(mem_anchors::kGSysOffViewportW);
    out_sys.viewport_h              = read_head_u32(mem_anchors::kGSysOffViewportH);
    out_sys.main_loop_frame_counter = read_head_u32(mem_anchors::kGSysOffMainLoopFrameCount);
    out_sys.xfb_front_ptr           = read_head_u32(mem_anchors::kGSysOffXfbFrontPtr);
    out_sys.xfb_back_ptr            = read_head_u32(mem_anchors::kGSysOffXfbBackPtr);
    out_sys.xfb_active_draw_ptr     = read_head_u32(mem_anchors::kGSysOffXfbActiveDrawPtr);
    out_sys.last_vi_retrace_count   = read_head_u32(mem_anchors::kGSysOffLastViRetraceCount);
    out_sys.difficulty_unlock_flags = read_head_u32(mem_anchors::kGSysOffDifficultyUnlocks);
    out_sys.v_rated_unlocked        = (out_sys.difficulty_unlock_flags & 0x01u) != 0u;
    out_sys.ultra_v_rated_unlocked  = (out_sys.difficulty_unlock_flags & 0x02u) != 0u;

    if (!read_be_u32_cb(reader, g_sys_base_vaddr + mem_anchors::kGSysOffVfxActiveBitmask,
                        out_sys.vfx_active_bitmask, out_err)) {
        return false;
    }
    if (!read_be_u8_cb(reader, g_sys_base_vaddr + mem_anchors::kGSysOffDisplayFadeState,
                       out_sys.display_fade_or_clear, out_err)) {
        return false;
    }
    if (!read_be_f32_cb(reader, g_sys_base_vaddr + mem_anchors::kGSysOffCameraFovyDeg,
                        out_sys.camera_fovy_deg, out_err)) {
        return false;
    }
    out_sys.camera_fovy_finite = std::isfinite(out_sys.camera_fovy_deg);
    return true;
}

bool VjMcpMemoryWatch::decode_g_sys_from_globals(
    const MemReadCallback& reader,
    DecodedGSys& out_sys,
    std::string& out_err
) {
    out_sys = DecodedGSys{};
    out_err.clear();
    if (!reader) {
        out_err = "memory read callback is null";
        return false;
    }

    uint32_t g_sys_ptr = 0u;
    if (!read_be_u32_cb(reader, mem_anchors::kGSysPtrAddr, g_sys_ptr, out_err)) {
        return false;
    }
    if (g_sys_ptr == 0u) {
        out_err = "g_sys pointer at global anchor is null";
        return false;
    }

    uint32_t flags = 0u;
    std::string flags_err;
    const bool got_flags = read_be_u32_cb(reader, mem_anchors::kGSysFlagsAddr, flags, flags_err);

    if (!decode_g_sys_at(g_sys_ptr, reader, out_sys, out_err)) {
        return false;
    }
    if (got_flags) {
        out_sys.g_sys_flags          = flags;
        out_sys.has_g_sys_flags      = true;
        out_sys.fast_title_skip_flag = (flags & 0x00002000u) != 0u;
        out_sys.soft_reset_requested = (flags & 0x28000000u) == 0x08000000u;
    }
    return true;
}

bool VjMcpMemoryWatch::decode_g_title_ctx_at(
    uint32_t title_ctx_base_vaddr,
    const MemReadCallback& reader,
    DecodedGTitleCtx& out_ctx,
    std::string& out_err
) {
    out_ctx = DecodedGTitleCtx{};
    out_err.clear();

    if (!reader) {
        out_err = "memory read callback is null";
        return false;
    }
    if (!is_valid_mem1_range(title_ctx_base_vaddr, mem_anchors::kGTitleCtxSizeBytes)) {
        out_err = "g_title_ctx base address + 664 bytes is outside MEM1";
        return false;
    }

    std::vector<uint8_t> raw;
    if (!reader(title_ctx_base_vaddr, mem_anchors::kGTitleCtxSizeBytes, raw, out_err)) {
        if (out_err.empty()) {
            out_err = "failed reading g_title_ctx block";
        }
        return false;
    }
    if (raw.size() != mem_anchors::kGTitleCtxSizeBytes) {
        out_err = "unexpected byte count reading g_title_ctx block";
        return false;
    }

    out_ctx.base_vaddr                 = title_ctx_base_vaddr;
    out_ctx.major_state                = static_cast<int8_t>(raw[mem_anchors::kTitleOffMajorState]);
    out_ctx.sub_state                  = static_cast<int8_t>(raw[mem_anchors::kTitleOffSubState]);
    out_ctx.prog_scan_state            = raw[mem_anchors::kTitleOffProgScanState];
    out_ctx.prog_scan_cursor           = raw[mem_anchors::kTitleOffProgScanCursor];
    out_ctx.difficulty_cursor_or_ready = raw[mem_anchors::kTitleOffDifficultyReady];
    out_ctx.prog_scan_timer_frames     = decode_be_u32(raw.data() + mem_anchors::kTitleOffProgScanTimer);
    out_ctx.title_transition_param     = decode_be_f32(raw.data() + mem_anchors::kTitleOffTransitionParam);
    out_ctx.transition_param_finite    = std::isfinite(out_ctx.title_transition_param);
    out_ctx.intro_frame_counter        = decode_be_u32(raw.data() + mem_anchors::kTitleOffIntroFrameCounter);
    out_ctx.async_dat_req_handle       = decode_be_u32(raw.data() + mem_anchors::kTitleOffAsyncDatReqHandle);
    out_ctx.title_menu_phase           = static_cast<int8_t>(raw[mem_anchors::kTitleOffTitleMenuPhase]);
    out_ctx.logo_root_obj              = decode_be_u32(raw.data() + mem_anchors::kTitleOffLogoRootObj);
    for (size_t i = 0u; i < out_ctx.logo_layer_objs.size(); ++i) {
        out_ctx.logo_layer_objs[i] = decode_be_u32(
            raw.data() + mem_anchors::kTitleOffLogoLayerObj1 + static_cast<uint32_t>(i * 4u)
        );
    }
    out_ctx.title_menu_panel_obj  = decode_be_u32(raw.data() + mem_anchors::kTitleOffTitleMenuPanelObj);
    out_ctx.difficulty_header_obj = decode_be_u32(raw.data() + mem_anchors::kTitleOffDifficultyHdrObj);
    out_ctx.stage_label           = title_major_state_label(out_ctx.major_state);
    return true;
}

bool VjMcpMemoryWatch::decode_g_title_ctx_from_globals(
    const MemReadCallback& reader,
    DecodedGTitleCtx& out_ctx,
    std::string& out_err
) {
    out_ctx = DecodedGTitleCtx{};
    out_err.clear();
    if (!reader) {
        out_err = "memory read callback is null";
        return false;
    }

    uint32_t ctx_ptr = 0u;
    std::string ptr_err;
    if (read_be_u32_cb(reader, mem_anchors::kGTitleCtxPtrAddr, ctx_ptr, ptr_err) &&
        is_valid_mem1_range(ctx_ptr, mem_anchors::kGTitleCtxSizeBytes)) {
        return decode_g_title_ctx_at(ctx_ptr, reader, out_ctx, out_err);
    }
    return decode_g_title_ctx_at(mem_anchors::kGTitleCtxBssAddr, reader, out_ctx, out_err);
}

std::string VjMcpMemoryWatch::title_major_state_label(int8_t major_state) {
    switch (major_state) {
    case 0:  return "0_boot_prog_scan";
    case 1:  return "1_title_dat_kickoff";
    case 2:  return "2_title_dat_wait";
    case 3:  return "3_logo_and_intro_movie";
    case 4:  return "4_title_menu_entrance";
    case 5:  return "5_title_menu_interactive";
    case 6:  return "6_difficulty_select";
    default: return "unknown_or_inactive";
    }
}

std::string VjMcpMemoryWatch::json_escape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 4u);
    for (const unsigned char c : s) {
        switch (c) {
        case '"':  out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20u) {
                char buf[8];
                std::snprintf(buf, sizeof(buf), "\\u%04X", static_cast<unsigned int>(c));
                out += buf;
            } else {
                out.push_back(static_cast<char>(c));
            }
            break;
        }
    }
    return out;
}

std::string VjMcpMemoryWatch::hex_u32(uint32_t val) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "0x%08X", val);
    return std::string(buf);
}

std::string VjMcpMemoryWatch::format_gsys_json(const DecodedGSys& sys) {
    std::ostringstream os;
    os << std::fixed << std::setprecision(4);
    os << "{"
       << "\"base_vaddr\":\"" << hex_u32(sys.base_vaddr) << "\","
       << "\"viewport\":[" << sys.viewport_x << "," << sys.viewport_y << ","
                           << sys.viewport_w << "," << sys.viewport_h << "],"
       << "\"main_loop_frame_counter\":" << sys.main_loop_frame_counter << ","
       << "\"xfb_front_ptr\":\"" << hex_u32(sys.xfb_front_ptr) << "\","
       << "\"xfb_back_ptr\":\"" << hex_u32(sys.xfb_back_ptr) << "\","
       << "\"xfb_active_draw_ptr\":\"" << hex_u32(sys.xfb_active_draw_ptr) << "\","
       << "\"last_vi_retrace_count\":" << sys.last_vi_retrace_count << ","
       << "\"difficulty_unlock_flags\":\"" << hex_u32(sys.difficulty_unlock_flags) << "\","
       << "\"v_rated_unlocked\":" << (sys.v_rated_unlocked ? "true" : "false") << ","
       << "\"ultra_v_rated_unlocked\":" << (sys.ultra_v_rated_unlocked ? "true" : "false") << ","
       << "\"vfx_active_bitmask\":\"" << hex_u32(sys.vfx_active_bitmask) << "\","
       << "\"display_fade_or_clear\":" << static_cast<uint32_t>(sys.display_fade_or_clear) << ","
       << "\"camera_fovy_deg\":";
    if (sys.camera_fovy_finite) {
        os << sys.camera_fovy_deg;
    } else {
        os << "null";
    }
    if (sys.has_g_sys_flags) {
        os << ",\"g_sys_flags\":\"" << hex_u32(sys.g_sys_flags) << "\""
           << ",\"soft_reset_requested\":" << (sys.soft_reset_requested ? "true" : "false")
           << ",\"fast_title_skip_flag\":" << (sys.fast_title_skip_flag ? "true" : "false");
    }
    os << "}";
    return os.str();
}

std::string VjMcpMemoryWatch::format_title_ctx_json(const DecodedGTitleCtx& ctx) {
    std::ostringstream os;
    os << std::fixed << std::setprecision(4);
    os << "{"
       << "\"base_vaddr\":\"" << hex_u32(ctx.base_vaddr) << "\","
       << "\"major_state\":" << static_cast<int32_t>(ctx.major_state) << ","
       << "\"sub_state\":" << static_cast<int32_t>(ctx.sub_state) << ","
       << "\"stage_label\":\"" << json_escape(ctx.stage_label) << "\","
       << "\"prog_scan_state\":" << static_cast<uint32_t>(ctx.prog_scan_state) << ","
       << "\"prog_scan_cursor\":" << static_cast<uint32_t>(ctx.prog_scan_cursor) << ","
       << "\"difficulty_cursor_or_ready\":" << static_cast<uint32_t>(ctx.difficulty_cursor_or_ready) << ","
       << "\"prog_scan_timer_frames\":" << ctx.prog_scan_timer_frames << ","
       << "\"title_transition_param\":";
    if (ctx.transition_param_finite) {
        os << ctx.title_transition_param;
    } else {
        os << "null";
    }
    os << ",\"intro_frame_counter\":" << ctx.intro_frame_counter
       << ",\"async_dat_req_handle\":\"" << hex_u32(ctx.async_dat_req_handle) << "\""
       << ",\"title_menu_phase\":" << static_cast<int32_t>(ctx.title_menu_phase)
       << ",\"logo_root_obj\":\"" << hex_u32(ctx.logo_root_obj) << "\""
       << ",\"title_menu_panel_obj\":\"" << hex_u32(ctx.title_menu_panel_obj) << "\""
       << ",\"difficulty_header_obj\":\"" << hex_u32(ctx.difficulty_header_obj) << "\""
       << "}";
    return os.str();
}

std::string VjMcpMemoryWatch::format_diff_json(const RangeDiffResult& diff, size_t max_entries) {
    std::ostringstream os;
    os << "{"
       << "\"base_vaddr\":\"" << hex_u32(diff.base_vaddr) << "\","
       << "\"bytes_compared\":" << diff.bytes_compared << ","
       << "\"changed_byte_count\":" << diff.changed_byte_count << ","
       << "\"changed_word_count\":" << diff.changed_word_count << ","
       << "\"word_diffs\":[";
    const size_t limit = std::min(diff.word_diffs.size(), max_entries);
    for (size_t i = 0u; i < limit; ++i) {
        const auto& w = diff.word_diffs[i];
        if (i > 0u) {
            os << ",";
        }
        os << "{"
           << "\"vaddr\":\"" << hex_u32(w.vaddr) << "\","
           << "\"offset\":" << w.offset << ","
           << "\"before\":\"" << hex_u32(w.before_u32) << "\","
           << "\"after\":\"" << hex_u32(w.after_u32) << "\","
           << "\"xor\":\"" << hex_u32(w.xor_mask) << "\","
           << "\"delta\":" << w.signed_delta
           << "}";
    }
    os << "]}";
    return os.str();
}

std::string VjMcpMemoryWatch::format_hit_history_json(const std::vector<WatchHitEvent>& hits, size_t max_entries) {
    std::ostringstream os;
    os << "{\"count\":" << hits.size() << ",\"hits\":[";
    const size_t start = hits.size() > max_entries ? (hits.size() - max_entries) : 0u;
    for (size_t i = start; i < hits.size(); ++i) {
        const auto& h = hits[i];
        if (i > start) {
            os << ",";
        }
        const char* kind_str = "WRITE";
        if (h.access_kind == WatchAccessKind::Read) {
            kind_str = "READ";
        } else if (h.access_kind == WatchAccessKind::ReadWrite) {
            kind_str = "READ_WRITE";
        }
        os << "{"
           << "\"wp_id\":" << h.watchpoint_id << ","
           << "\"vaddr\":\"" << hex_u32(h.access_vaddr) << "\","
           << "\"size\":" << h.access_size << ","
           << "\"kind\":\"" << kind_str << "\","
           << "\"pc\":\"" << hex_u32(h.pc) << "\","
           << "\"frame\":" << h.frame_index << ","
           << "\"old\":\"" << hex_u32(h.old_value) << "\","
           << "\"new\":\"" << hex_u32(h.new_value) << "\","
           << "\"label\":\"" << json_escape(h.label) << "\""
           << "}";
    }
    os << "]}";
    return os.str();
}

} // namespace vj::mcp
