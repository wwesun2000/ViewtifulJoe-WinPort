#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Unified Dolphin HLE Subsystem Bridge
// Coordinates GX Shadow State, VI/EXI/SI Controllers, REL Module Lifecycle,
// Async DVD FST VFS Dispatch, and 16 MiB ARAM DMA Engine with Deterministic
// Frame-Step and Sub-Frame Tick APIs.
// Standalone C++20, zero <windows.h> dependency.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

#include "vj_aram_dma_engine.hpp"
#include "vj_dolphin_gx_state.hpp"
#include "vj_dolphin_vi_exi_si.hpp"
#include "vj_dvd_fst_vfs.hpp"
#include "vj_rel_module_loader.hpp"

namespace vj::runtime {

struct HleBridgeConfig {
    ViConfig       vi_config{};
    SiPollConfig   si_poll_config{};
    DvdTimingModel dvd_timing{};

    uint64_t dvd_cycles_per_frame  = 200000ull;
    uint32_t aram_chunks_per_frame = 16u;
    uint32_t aram_chunk_size_bytes = kArqDefaultChunkBytes;

    // Synthetic clean-room virtual memory window for REL loading (non-0x80xxxxxx default)
    uint32_t rel_region_base_vaddr = 0x01000000u;
    size_t   rel_region_size_bytes = 256u * 1024u;

    uint32_t initial_rtc_seconds   = 0u;
    bool     auto_connect_port0    = true;
};

struct HleFrameStepResult {
    uint64_t    frame_index            = 0ull;
    uint32_t    vi_retraces            = 0u;
    uint32_t    vi_lines_advanced      = 0u;
    uint32_t    si_polls_executed      = 0u;
    uint32_t    dvd_requests_completed = 0u;
    uint32_t    aram_chunks_processed  = 0u;
    uint64_t    gx_pipeline_hash       = 0ull;
    CelPassKind gx_cel_pass            = CelPassKind::Standard3D;
};

struct LoadedRelRecord {
    uint32_t                    module_id             = 0u;
    uint32_t                    base_vaddr            = 0u;
    uint32_t                    bss_vaddr             = 0u;
    uint32_t                    total_allocated_bytes = 0u;
    uint32_t                    prolog_vaddr          = 0u;
    uint32_t                    epilog_vaddr          = 0u;
    uint32_t                    unresolved_vaddr      = 0u;
    uint32_t                    relocations_applied   = 0u;
    bool                        linked                = false;
    std::vector<RelSectionInfo> sections{};
};

struct RelLifecycleResult {
    bool            ok = false;
    std::string     error{};
    LoadedRelRecord record{};
    RelRelocStats   reloc_stats{};
};

struct HleBridgeSnapshot {
    uint64_t           frames_stepped       = 0ull;
    uint64_t           total_vi_retraces    = 0ull;
    uint64_t           total_si_polls       = 0ull;
    uint64_t           total_dvd_completed  = 0ull;
    uint64_t           total_aram_chunks    = 0ull;
    size_t             loaded_rel_count     = 0u;

    ViStateSnapshot    vi{};
    uint64_t           exi_total_dma_bytes  = 0ull;
    uint32_t           exi_rtc_seconds      = 0u;
    uint32_t           si_total_polls       = 0u;
    VfsStats           dvd_stats{};
    size_t             dvd_pending_requests = 0u;
    AramAllocatorStats aram_alloc{};
    ArqStats           aram_arq{};
    size_t             aram_pending_high    = 0u;
    size_t             aram_pending_low     = 0u;
    uint64_t           gx_pipeline_hash     = 0ull;
};

class VjHleSubsystemBridge {
public:
    explicit VjHleSubsystemBridge(const HleBridgeConfig& config = HleBridgeConfig{});
    ~VjHleSubsystemBridge() = default;

    VjHleSubsystemBridge(const VjHleSubsystemBridge&) = delete;
    VjHleSubsystemBridge& operator=(const VjHleSubsystemBridge&) = delete;

    // Resets all owned HLE subsystems and bridge counters to configured defaults.
    void reset();

    // Deterministic single-frame step coordinating VI, SI, EXI RTC, DVD VFS, ARAM DMA, and GX.
    HleFrameStepResult step_frame();

    // Deterministic sub-frame / custom-budget step.
    HleFrameStepResult step_microseconds(
        double delta_us,
        uint64_t dvd_cycle_budget,
        uint32_t max_aram_chunks
    );

    // Drains queued ARAM DMA and pending DVD VFS reads; returns total completed operations.
    uint32_t flush_pending_io(
        uint64_t max_dvd_cycles_per_iter = 1000000ull,
        uint32_t max_iters = 64u
    );

    // Parses, loads into RelMemoryRegion, and applies relocations for a GameCube .rel module.
    RelLifecycleResult load_and_link_rel(
        std::span<const uint8_t> raw_rel_bytes,
        uint32_t load_vaddr = 0u,
        const RelExternalSectionResolver& external_resolver = {}
    );

    // Unlinks and removes a previously loaded REL module by ID, zeroing its allocated window.
    bool unlink_rel(uint32_t module_id);

    [[nodiscard]] const LoadedRelRecord* find_loaded_rel(uint32_t module_id) const noexcept;
    [[nodiscard]] std::vector<LoadedRelRecord> list_loaded_rels() const;

    void set_dvd_cycles_per_frame(uint64_t cycles) noexcept { dvd_cycles_per_frame_ = cycles; }
    void set_aram_chunks_per_frame(uint32_t chunks) noexcept { aram_chunks_per_frame_ = chunks; }

    [[nodiscard]] uint64_t dvd_cycles_per_frame() const noexcept { return dvd_cycles_per_frame_; }
    [[nodiscard]] uint32_t aram_chunks_per_frame() const noexcept { return aram_chunks_per_frame_; }

    [[nodiscard]] HleBridgeSnapshot snapshot() const;

    [[nodiscard]] const VjGxShadowState& gx() const noexcept { return gx_; }
    [[nodiscard]] VjGxShadowState& gx() noexcept { return gx_; }

    [[nodiscard]] const ViController& vi() const noexcept { return vi_; }
    [[nodiscard]] ViController& vi() noexcept { return vi_; }

    [[nodiscard]] const ExiBus& exi() const noexcept { return exi_; }
    [[nodiscard]] ExiBus& exi() noexcept { return exi_; }

    [[nodiscard]] const SiController& si() const noexcept { return si_; }
    [[nodiscard]] SiController& si() noexcept { return si_; }

    [[nodiscard]] const RelMemoryRegion& rel_memory() const noexcept { return rel_memory_; }
    [[nodiscard]] RelMemoryRegion& rel_memory() noexcept { return rel_memory_; }

    [[nodiscard]] const VjDvdFstVfs& dvd_vfs() const noexcept { return dvd_vfs_; }
    [[nodiscard]] VjDvdFstVfs& dvd_vfs() noexcept { return dvd_vfs_; }

    [[nodiscard]] const VjAramDmaEngine& aram() const noexcept { return aram_; }
    [[nodiscard]] VjAramDmaEngine& aram() noexcept { return aram_; }

private:
    static uint32_t align_up_32(uint32_t value) noexcept;
    void apply_initial_config();
    void advance_rtc_by_us(double delta_us) noexcept;

    HleBridgeConfig config_{};

    VjGxShadowState gx_{};
    ViController    vi_{};
    ExiBus          exi_{};
    SiController    si_{};
    RelMemoryRegion rel_memory_;
    VjDvdFstVfs     dvd_vfs_{};
    VjAramDmaEngine aram_{};

    std::unordered_map<uint32_t, LoadedRelRecord> loaded_rels_{};
    uint32_t                                      rel_next_alloc_vaddr_ = 0u;

    uint64_t dvd_cycles_per_frame_  = 200000ull;
    uint32_t aram_chunks_per_frame_ = 16u;

    uint64_t frames_stepped_        = 0ull;
    uint64_t total_vi_retraces_     = 0ull;
    uint64_t total_si_polls_        = 0ull;
    uint64_t total_dvd_completed_   = 0ull;
    uint64_t total_aram_chunks_     = 0ull;
    double   rtc_accum_us_          = 0.0;
};

} // namespace vj::runtime
