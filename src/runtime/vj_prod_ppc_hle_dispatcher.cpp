#include "vj_prod_ppc_hle_dispatcher.hpp"

#include <charconv>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace vj::runtime {

namespace {

bool parse_u32_token(std::string_view token, uint32_t& out_val) noexcept {
    while (!token.empty() && (token.front() == ' ' || token.front() == '\t' || token.front() == '"')) {
        token.remove_prefix(1u);
    }
    while (!token.empty() && (token.back() == ' ' || token.back() == '\t' || token.back() == '"' || token.back() == ',')) {
        token.remove_suffix(1u);
    }
    if (token.empty()) {
        return false;
    }

    int base = 10;
    if (token.size() > 2u && token[0] == '0' && (token[1] == 'x' || token[1] == 'X')) {
        token.remove_prefix(2u);
        base = 16;
    }
    if (token.empty()) {
        return false;
    }

    uint64_t parsed = 0ull;
    const char* begin = token.data();
    const char* end   = token.data() + token.size();
    const auto res = std::from_chars(begin, end, parsed, base);
    if (res.ec != std::errc{} || res.ptr != end || parsed > 0xFFFFFFFFull) {
        return false;
    }
    out_val = static_cast<uint32_t>(parsed);
    return true;
}

bool extract_quoted_string_after(std::string_view slice, std::string_view key, std::string& out_str) {
    const size_t kpos = slice.find(key);
    if (kpos == std::string_view::npos) {
        return false;
    }
    const size_t colon = slice.find(':', kpos + key.size());
    if (colon == std::string_view::npos) {
        return false;
    }
    const size_t q1 = slice.find('"', colon + 1u);
    if (q1 == std::string_view::npos) {
        return false;
    }
    const size_t q2 = slice.find('"', q1 + 1u);
    if (q2 == std::string_view::npos) {
        return false;
    }
    out_str.assign(slice.substr(q1 + 1u, q2 - q1 - 1u));
    return true;
}

} // namespace

std::string_view prod_hook_status_name(ProdHookStatus status) noexcept {
    switch (status) {
        case ProdHookStatus::Ok:                   return "Ok";
        case ProdHookStatus::NullHandler:          return "NullHandler";
        case ProdHookStatus::UnalignedAddress:     return "UnalignedAddress";
        case ProdHookStatus::OutOfTextSection:     return "OutOfTextSection";
        case ProdHookStatus::NonEntryHookRejected: return "NonEntryHookRejected";
        case ProdHookStatus::DuplicateEntry:       return "DuplicateEntry";
    }
    return "Unknown";
}

void VjProdPpcHleDispatcher::configure(const ProdPpcDispatcherConfig& cfg) noexcept {
    cfg_ = cfg;
    cfg_.connected_pad_mask = static_cast<uint8_t>(cfg_.connected_pad_mask & 0x0Fu);
    if (cfg_.insn_budget_frame == 0u) {
        cfg_.insn_budget_frame = 100000u;
    }
    if (cfg_.ticks_per_vi_frame == 0ull) {
        cfg_.ticks_per_vi_frame = kTicksPerFrame60;
    }
}

void VjProdPpcHleDispatcher::reset() noexcept {
    known_entries_.clear();
    hooks_.clear();
    alarms_.clear();
    frame_index_           = 0ull;
    vi_retrace_count_      = 0u;
    os_timebase_ticks_     = 0ull;
    rejected_null_         = 0u;
    rejected_unaligned_    = 0u;
    rejected_out_of_text_  = 0u;
    rejected_non_entry_    = 0u;
    rejected_duplicate_    = 0u;
    total_insns_executed_  = 0ull;
    total_hook_dispatches_ = 0ull;
    total_mmu_checks_      = 0ull;
    total_mmu_faults_      = 0ull;
    last_fault_vaddr_      = 0u;
}

bool VjProdPpcHleDispatcher::is_in_text_section(uint32_t ppc_va) const noexcept {
    return (cfg_.text_end > cfg_.text_start) &&
           (ppc_va >= cfg_.text_start) &&
           (ppc_va < cfg_.text_end);
}

bool VjProdPpcHleDispatcher::is_known_entry(uint32_t ppc_va) const noexcept {
    return known_entries_.find(ppc_va) != known_entries_.end();
}

bool VjProdPpcHleDispatcher::register_known_entry(uint32_t ppc_va, std::string_view symbol_name) {
    if ((ppc_va & 3u) != 0u || !is_in_text_section(ppc_va) || symbol_name.empty()) {
        return false;
    }
    known_entries_[ppc_va] = std::string(symbol_name);
    return true;
}

size_t VjProdPpcHleDispatcher::load_text_symbols_json(std::string_view json_text) {
    size_t loaded = 0u;
    size_t pos    = 0u;

    const size_t syms_key = json_text.find("\"symbols\"");
    if (syms_key != std::string_view::npos) {
        pos = syms_key;
    }

    while (pos < json_text.size()) {
        const size_t obj_start = json_text.find('{', pos);
        if (obj_start == std::string_view::npos) {
            break;
        }
        const size_t obj_end = json_text.find('}', obj_start + 1u);
        if (obj_end == std::string_view::npos) {
            break;
        }
        const std::string_view obj = json_text.substr(obj_start, obj_end - obj_start + 1u);
        pos = obj_end + 1u;

        const size_t addr_key = obj.find("\"address\"");
        if (addr_key == std::string_view::npos) {
            continue;
        }
        const size_t colon = obj.find(':', addr_key + 9u);
        if (colon == std::string_view::npos) {
            continue;
        }
        size_t val_end = obj.find_first_of(",}", colon + 1u);
        if (val_end == std::string_view::npos) {
            val_end = obj.size();
        }
        uint32_t va = 0u;
        if (!parse_u32_token(obj.substr(colon + 1u, val_end - (colon + 1u)), va)) {
            continue;
        }

        std::string sym_name;
        if (!extract_quoted_string_after(obj, "\"name\"", sym_name) || sym_name.empty()) {
            continue;
        }
        if (register_known_entry(va, sym_name)) {
            ++loaded;
        }
    }
    return loaded;
}

bool VjProdPpcHleDispatcher::load_text_symbols_file(const std::filesystem::path& path, size_t& out_loaded) {
    out_loaded = 0u;
    std::ifstream in(path, std::ios::in | std::ios::binary);
    if (!in.is_open()) {
        return false;
    }
    std::ostringstream oss;
    oss << in.rdbuf();
    in.close();
    out_loaded = load_text_symbols_json(oss.str());
    return out_loaded > 0u;
}

ProdHookStatus VjProdPpcHleDispatcher::register_hook(
    uint32_t ppc_va,
    std::string_view handler_label,
    ProdPpcHookFn handler,
    bool allow_override
) {
    if (handler == nullptr) {
        ++rejected_null_;
        return ProdHookStatus::NullHandler;
    }
    if ((ppc_va & 3u) != 0u) {
        ++rejected_unaligned_;
        return ProdHookStatus::UnalignedAddress;
    }
    if (!is_in_text_section(ppc_va)) {
        ++rejected_out_of_text_;
        return ProdHookStatus::OutOfTextSection;
    }
    const auto sym_it = known_entries_.find(ppc_va);
    if (sym_it == known_entries_.end()) {
        ++rejected_non_entry_;
        return ProdHookStatus::NonEntryHookRejected;
    }
    const auto existing = hooks_.find(ppc_va);
    if (existing != hooks_.end() && !allow_override) {
        ++rejected_duplicate_;
        return ProdHookStatus::DuplicateEntry;
    }

    ProdPpcRegisteredHook entry{};
    entry.ppc_va        = ppc_va;
    entry.symbol_name   = sym_it->second;
    entry.handler_label = std::string(handler_label);
    entry.handler       = handler;
    entry.call_count    = (existing != hooks_.end()) ? existing->second.call_count : 0ull;
    hooks_[ppc_va]      = std::move(entry);
    return ProdHookStatus::Ok;
}

const ProdPpcRegisteredHook* VjProdPpcHleDispatcher::find_hook(uint32_t ppc_va) const noexcept {
    const auto it = hooks_.find(ppc_va);
    return (it != hooks_.end()) ? &it->second : nullptr;
}

bool VjProdPpcHleDispatcher::dispatch_verified_hook(
    uint32_t ppc_va,
    void* user_ctx,
    uint32_t arg0,
    uint32_t arg1,
    int32_t& out_ret
) noexcept {
    const auto it = hooks_.find(ppc_va);
    if (it == hooks_.end() || it->second.handler == nullptr) {
        return false;
    }
    out_ret = it->second.handler(user_ctx, arg0, arg1);
    ++it->second.call_count;
    ++total_hook_dispatches_;
    return true;
}

void VjProdPpcHleDispatcher::schedule_alarm(uint32_t alarm_id, uint64_t fire_tick) {
    for (auto& alarm : alarms_) {
        if (alarm.alarm_id == alarm_id) {
            alarm.fire_tick = fire_tick;
            alarm.active    = true;
            return;
        }
    }
    ProdPpcAlarmEntry entry{};
    entry.alarm_id  = alarm_id;
    entry.fire_tick = fire_tick;
    entry.active    = true;
    alarms_.push_back(entry);
}

void VjProdPpcHleDispatcher::set_connected_pad_mask(uint8_t port_mask) noexcept {
    cfg_.connected_pad_mask = static_cast<uint8_t>(port_mask & 0x0Fu);
}

uint8_t VjProdPpcHleDispatcher::poll_si_ports_mask() const noexcept {
    return static_cast<uint8_t>(cfg_.connected_pad_mask & 0x0Fu);
}

uint32_t VjProdPpcHleDispatcher::poll_si_ports_count() const noexcept {
    return static_cast<uint32_t>(std::popcount(static_cast<unsigned int>(poll_si_ports_mask())));
}

ProdPpcFrameStepResult VjProdPpcHleDispatcher::step_frame(
    const std::vector<uint32_t>& pc_dispatch_queue,
    uint32_t insns_per_step,
    void* user_ctx
) noexcept {
    ProdPpcFrameStepResult res{};
    ++frame_index_;
    ++vi_retrace_count_;
    os_timebase_ticks_ += cfg_.ticks_per_vi_frame;

    res.frame_index       = frame_index_;
    res.vi_retrace_count  = vi_retrace_count_;
    res.os_timebase_ticks = os_timebase_ticks_;
    res.insn_budget_limit = cfg_.insn_budget_frame;

    const uint32_t step_cost = (insns_per_step == 0u) ? 1u : insns_per_step;
    for (const uint32_t pc : pc_dispatch_queue) {
        if (res.insns_executed + step_cost > cfg_.insn_budget_frame) {
            res.budget_exhausted = true;
            break;
        }
        if (!validate_mmu_access(pc, 4u, ProdMmuAccessKind::Fetch)) {
            continue;
        }
        res.insns_executed += step_cost;
        total_insns_executed_ += step_cost;

        int32_t hook_ret = 0;
        if (dispatch_verified_hook(pc, user_ctx, static_cast<uint32_t>(frame_index_), vi_retrace_count_, hook_ret)) {
            ++res.hooks_dispatched;
            res.last_hook_return = hook_ret;
        }
    }

    for (auto& alarm : alarms_) {
        if (alarm.active && os_timebase_ticks_ >= alarm.fire_tick) {
            alarm.active = false;
            ++res.alarms_fired;
        }
    }

    res.si_polled_port_mask  = poll_si_ports_mask();
    res.si_polled_port_count = poll_si_ports_count();
    res.mmu_faults_total     = total_mmu_faults_;
    return res;
}

ProdMmuRegionKind VjProdPpcHleDispatcher::classify_address(uint32_t vaddr) const noexcept {
    if (vaddr >= kMem1CachedBase && vaddr < kMem1CachedEnd) {
        return ProdMmuRegionKind::CachedMem1;
    }
    if (vaddr >= kMem1UncachedBase && vaddr < kMem1UncachedEnd) {
        return ProdMmuRegionKind::UncachedMem1;
    }
    if (vaddr >= kMmioBase && vaddr < kMmioEnd) {
        return ProdMmuRegionKind::HardwareMmio;
    }
    if (cfg_.enable_locked_l1 && vaddr >= kLockedL1Base && vaddr < kLockedL1End) {
        return ProdMmuRegionKind::LockedL1;
    }
    return ProdMmuRegionKind::Invalid;
}

bool VjProdPpcHleDispatcher::validate_mmu_access(
    uint32_t vaddr,
    uint32_t access_size,
    ProdMmuAccessKind kind
) noexcept {
    ++total_mmu_checks_;
    if (access_size == 0u) {
        ++total_mmu_faults_;
        last_fault_vaddr_ = vaddr;
        return false;
    }
    const uint64_t end64 = static_cast<uint64_t>(vaddr) + static_cast<uint64_t>(access_size);
    if (end64 > 0x100000000ull) {
        ++total_mmu_faults_;
        last_fault_vaddr_ = vaddr;
        return false;
    }

    const ProdMmuRegionKind region = classify_address(vaddr);
    if (region == ProdMmuRegionKind::Invalid) {
        ++total_mmu_faults_;
        last_fault_vaddr_ = vaddr;
        return false;
    }

    uint64_t region_end = 0ull;
    switch (region) {
        case ProdMmuRegionKind::CachedMem1:   region_end = kMem1CachedEnd; break;
        case ProdMmuRegionKind::UncachedMem1: region_end = kMem1UncachedEnd; break;
        case ProdMmuRegionKind::HardwareMmio: region_end = kMmioEnd; break;
        case ProdMmuRegionKind::LockedL1:     region_end = kLockedL1End; break;
        case ProdMmuRegionKind::Invalid:      region_end = 0ull; break;
    }

    if (end64 > region_end) {
        ++total_mmu_faults_;
        last_fault_vaddr_ = vaddr;
        return false;
    }
    if (kind == ProdMmuAccessKind::Fetch) {
        if ((vaddr & 3u) != 0u || region != ProdMmuRegionKind::CachedMem1 || !is_in_text_section(vaddr)) {
            ++total_mmu_faults_;
            last_fault_vaddr_ = vaddr;
            return false;
        }
    }
    return true;
}

bool VjProdPpcHleDispatcher::is_in_arena(uint32_t vaddr, uint32_t access_size) const noexcept {
    if (access_size == 0u || cfg_.arena_hi <= cfg_.arena_lo) {
        return false;
    }
    const uint64_t end64 = static_cast<uint64_t>(vaddr) + static_cast<uint64_t>(access_size);
    return (vaddr >= cfg_.arena_lo) && (end64 <= static_cast<uint64_t>(cfg_.arena_hi));
}

ProdPpcDispatcherStats VjProdPpcHleDispatcher::stats() const noexcept {
    ProdPpcDispatcherStats s{};
    s.known_entry_points    = known_entries_.size();
    s.registered_hooks      = hooks_.size();
    s.rejected_null         = rejected_null_;
    s.rejected_unaligned    = rejected_unaligned_;
    s.rejected_out_of_text  = rejected_out_of_text_;
    s.rejected_non_entry    = rejected_non_entry_;
    s.rejected_duplicate    = rejected_duplicate_;
    s.total_frames_stepped  = frame_index_;
    s.total_insns_executed  = total_insns_executed_;
    s.total_hook_dispatches = total_hook_dispatches_;
    s.total_mmu_checks      = total_mmu_checks_;
    s.total_mmu_faults      = total_mmu_faults_;
    s.last_fault_vaddr      = last_fault_vaddr_;
    return s;
}

} // namespace vj::runtime
