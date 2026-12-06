#include "vj_hle_subsystem_bridge.hpp"

#include <algorithm>
#include <cmath>

namespace vj::runtime {

uint32_t VjHleSubsystemBridge::align_up_32(uint32_t value) noexcept {
    return (value + 31u) & ~31u;
}

VjHleSubsystemBridge::VjHleSubsystemBridge(const HleBridgeConfig& config)
    : config_(config),
      rel_memory_(
          config.rel_region_base_vaddr,
          config.rel_region_size_bytes == 0u ? (64u * 1024u) : config.rel_region_size_bytes
      ),
      rel_next_alloc_vaddr_(config.rel_region_base_vaddr),
      dvd_cycles_per_frame_(config.dvd_cycles_per_frame),
      aram_chunks_per_frame_(config.aram_chunks_per_frame) {
    apply_initial_config();
}

void VjHleSubsystemBridge::apply_initial_config() {
    vi_.configure(config_.vi_config);
    vi_.flush();

    exi_.set_rtc_seconds(config_.initial_rtc_seconds);

    si_.set_poll_config(config_.si_poll_config);
    if (config_.auto_connect_port0) {
        (void)si_.connect_port(0u, SiDeviceType::StandardController);
    }

    dvd_vfs_.set_timing_model(config_.dvd_timing);
    aram_.set_chunk_size(config_.aram_chunk_size_bytes);
}

void VjHleSubsystemBridge::reset() {
    gx_.reset();
    vi_.reset();
    exi_.reset();
    si_.reset();
    dvd_vfs_.reset();
    aram_.reset();

    loaded_rels_.clear();
    (void)rel_memory_.zero_range(rel_memory_.base_vaddr(), rel_memory_.size_bytes());
    rel_next_alloc_vaddr_ = rel_memory_.base_vaddr();

    dvd_cycles_per_frame_ = config_.dvd_cycles_per_frame;
    aram_chunks_per_frame_ = config_.aram_chunks_per_frame;

    frames_stepped_ = 0ull;
    total_vi_retraces_ = 0ull;
    total_si_polls_ = 0ull;
    total_dvd_completed_ = 0ull;
    total_aram_chunks_ = 0ull;
    rtc_accum_us_ = 0.0;

    apply_initial_config();
}

void VjHleSubsystemBridge::advance_rtc_by_us(double delta_us) noexcept {
    if (delta_us <= 0.0) {
        return;
    }
    rtc_accum_us_ += delta_us;
    if (rtc_accum_us_ >= 1000000.0) {
        const double whole_sec_d = std::floor(rtc_accum_us_ / 1000000.0);
        const uint32_t whole_sec = static_cast<uint32_t>(whole_sec_d);
        rtc_accum_us_ -= whole_sec_d * 1000000.0;
        exi_.set_rtc_seconds(exi_.rtc_seconds() + whole_sec);
    }
}

HleFrameStepResult VjHleSubsystemBridge::step_frame() {
    const uint64_t lines_before = vi_.snapshot().total_lines_scanned;
    const uint32_t retraces = vi_.advance_one_frame();
    const uint64_t lines_after = vi_.snapshot().total_lines_scanned;
    const uint32_t lines_delta =
        (lines_after >= lines_before) ? static_cast<uint32_t>(lines_after - lines_before)
                                      : vi_.timing().total_lines;

    const uint32_t si_polls = si_.on_vi_lines_advanced(lines_delta, retraces > 0u);
    advance_rtc_by_us(static_cast<double>(vi_.timing().frame_duration_us));

    const uint32_t dvd_done = dvd_vfs_.tick_cycles(dvd_cycles_per_frame_);

    uint32_t aram_done = 0u;
    for (uint32_t i = 0u; i < aram_chunks_per_frame_; ++i) {
        if (!aram_.arq_process_one_chunk()) {
            break;
        }
        ++aram_done;
    }

    ++frames_stepped_;
    total_vi_retraces_ += retraces;
    total_si_polls_ += si_polls;
    total_dvd_completed_ += dvd_done;
    total_aram_chunks_ += aram_done;

    HleFrameStepResult res{};
    res.frame_index = frames_stepped_;
    res.vi_retraces = retraces;
    res.vi_lines_advanced = lines_delta;
    res.si_polls_executed = si_polls;
    res.dvd_requests_completed = dvd_done;
    res.aram_chunks_processed = aram_done;
    res.gx_pipeline_hash = gx_.compute_pipeline_hash();
    res.gx_cel_pass = gx_.detect_cel_pass().kind;
    return res;
}

HleFrameStepResult VjHleSubsystemBridge::step_microseconds(
    double delta_us,
    uint64_t dvd_cycle_budget,
    uint32_t max_aram_chunks
) {
    const uint64_t lines_before = vi_.snapshot().total_lines_scanned;
    const uint32_t retraces = (delta_us > 0.0) ? vi_.advance_microseconds(delta_us) : 0u;
    const uint64_t lines_after = vi_.snapshot().total_lines_scanned;
    const uint32_t lines_delta =
        (lines_after >= lines_before) ? static_cast<uint32_t>(lines_after - lines_before) : 0u;

    const uint32_t si_polls = si_.on_vi_lines_advanced(lines_delta, retraces > 0u);
    advance_rtc_by_us(delta_us);

    const uint32_t dvd_done = (dvd_cycle_budget > 0ull) ? dvd_vfs_.tick_cycles(dvd_cycle_budget) : 0u;

    uint32_t aram_done = 0u;
    for (uint32_t i = 0u; i < max_aram_chunks; ++i) {
        if (!aram_.arq_process_one_chunk()) {
            break;
        }
        ++aram_done;
    }

    total_vi_retraces_ += retraces;
    total_si_polls_ += si_polls;
    total_dvd_completed_ += dvd_done;
    total_aram_chunks_ += aram_done;

    HleFrameStepResult res{};
    res.frame_index = frames_stepped_;
    res.vi_retraces = retraces;
    res.vi_lines_advanced = lines_delta;
    res.si_polls_executed = si_polls;
    res.dvd_requests_completed = dvd_done;
    res.aram_chunks_processed = aram_done;
    res.gx_pipeline_hash = gx_.compute_pipeline_hash();
    res.gx_cel_pass = gx_.detect_cel_pass().kind;
    return res;
}

uint32_t VjHleSubsystemBridge::flush_pending_io(
    uint64_t max_dvd_cycles_per_iter,
    uint32_t max_iters
) {
    uint32_t total_completed = aram_.arq_flush_all();

    const uint64_t budget = (max_dvd_cycles_per_iter == 0ull) ? 1000000ull : max_dvd_cycles_per_iter;
    for (uint32_t iter = 0u; iter < max_iters; ++iter) {
        if (dvd_vfs_.pending_request_count() == 0u) {
            break;
        }
        const uint32_t done = dvd_vfs_.tick_cycles(budget);
        total_completed += done;
        total_dvd_completed_ += done;
        if (done == 0u && dvd_vfs_.pending_request_count() == 0u) {
            break;
        }
    }

    return total_completed;
}

RelLifecycleResult VjHleSubsystemBridge::load_and_link_rel(
    std::span<const uint8_t> raw_rel_bytes,
    uint32_t load_vaddr,
    const RelExternalSectionResolver& external_resolver
) {
    RelLifecycleResult out{};

    const RelParseResult parsed = RelModuleLoader::parse_rel(raw_rel_bytes);
    if (!parsed.ok) {
        out.error = parsed.error.empty() ? std::string("REL parse failed") : parsed.error;
        return out;
    }

    const uint32_t target_vaddr =
        (load_vaddr != 0u) ? align_up_32(load_vaddr) : align_up_32(rel_next_alloc_vaddr_);

    const RelLoadResult loaded = RelModuleLoader::load_into_memory(
        parsed.module,
        rel_memory_,
        target_vaddr
    );
    if (!loaded.ok) {
        out.error = loaded.error.empty() ? std::string("REL load_into_memory failed") : loaded.error;
        return out;
    }

    auto combined_resolver = [this, &external_resolver](
        uint32_t module_id,
        uint8_t section_idx,
        uint32_t& out_section_vaddr
    ) -> bool {
        if (external_resolver && external_resolver(module_id, section_idx, out_section_vaddr)) {
            return true;
        }
        const auto it = loaded_rels_.find(module_id);
        if (it != loaded_rels_.end()) {
            for (const RelSectionInfo& sec : it->second.sections) {
                if (sec.index == section_idx && sec.loaded_vaddr != 0u) {
                    out_section_vaddr = sec.loaded_vaddr;
                    return true;
                }
            }
        }
        return false;
    };

    const RelRelocStats reloc = RelModuleLoader::apply_relocations(
        parsed.module,
        loaded.loaded_sections,
        rel_memory_,
        combined_resolver
    );
    out.reloc_stats = reloc;
    if (!reloc.ok) {
        out.error = reloc.error.empty() ? std::string("REL apply_relocations failed") : reloc.error;
        return out;
    }

    LoadedRelRecord rec{};
    rec.module_id = loaded.module_id;
    rec.base_vaddr = loaded.base_vaddr;
    rec.bss_vaddr = loaded.bss_vaddr;
    rec.total_allocated_bytes = loaded.total_allocated_bytes;
    rec.prolog_vaddr = loaded.prolog_vaddr;
    rec.epilog_vaddr = loaded.epilog_vaddr;
    rec.unresolved_vaddr = loaded.unresolved_vaddr;
    rec.relocations_applied = reloc.applied_count;
    rec.linked = true;
    rec.sections = loaded.loaded_sections;

    loaded_rels_[rec.module_id] = rec;
    const uint32_t alloc_end = align_up_32(loaded.base_vaddr + loaded.total_allocated_bytes);
    if (alloc_end > rel_next_alloc_vaddr_) {
        rel_next_alloc_vaddr_ = alloc_end;
    }

    out.ok = true;
    out.record = rec;
    return out;
}

bool VjHleSubsystemBridge::unlink_rel(uint32_t module_id) {
    const auto it = loaded_rels_.find(module_id);
    if (it == loaded_rels_.end()) {
        return false;
    }
    if (it->second.total_allocated_bytes > 0u &&
        rel_memory_.contains(it->second.base_vaddr, it->second.total_allocated_bytes)) {
        (void)rel_memory_.zero_range(it->second.base_vaddr, it->second.total_allocated_bytes);
    }
    loaded_rels_.erase(it);
    if (loaded_rels_.empty()) {
        rel_next_alloc_vaddr_ = rel_memory_.base_vaddr();
    }
    return true;
}

const LoadedRelRecord* VjHleSubsystemBridge::find_loaded_rel(uint32_t module_id) const noexcept {
    const auto it = loaded_rels_.find(module_id);
    if (it == loaded_rels_.end()) {
        return nullptr;
    }
    return &it->second;
}

std::vector<LoadedRelRecord> VjHleSubsystemBridge::list_loaded_rels() const {
    std::vector<LoadedRelRecord> out;
    out.reserve(loaded_rels_.size());
    for (const auto& kv : loaded_rels_) {
        out.push_back(kv.second);
    }
    std::sort(
        out.begin(),
        out.end(),
        [](const LoadedRelRecord& a, const LoadedRelRecord& b) {
            return a.module_id < b.module_id;
        }
    );
    return out;
}

HleBridgeSnapshot VjHleSubsystemBridge::snapshot() const {
    HleBridgeSnapshot snap{};
    snap.frames_stepped = frames_stepped_;
    snap.total_vi_retraces = total_vi_retraces_;
    snap.total_si_polls = total_si_polls_;
    snap.total_dvd_completed = total_dvd_completed_;
    snap.total_aram_chunks = total_aram_chunks_;
    snap.loaded_rel_count = loaded_rels_.size();

    snap.vi = vi_.snapshot();
    snap.exi_total_dma_bytes = exi_.total_dma_bytes();
    snap.exi_rtc_seconds = exi_.rtc_seconds();
    snap.si_total_polls = si_.total_polls();
    snap.dvd_stats = dvd_vfs_.stats();
    snap.dvd_pending_requests = dvd_vfs_.pending_request_count();
    snap.aram_alloc = aram_.allocator_stats();
    snap.aram_arq = aram_.arq_stats();
    snap.aram_pending_high = aram_.pending_high_count();
    snap.aram_pending_low = aram_.pending_low_count();
    snap.gx_pipeline_hash = gx_.compute_pipeline_hash();
    return snap;
}

} // namespace vj::runtime
