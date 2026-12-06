#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Heavy TAS Rewind, DTM Movie & Savestate Delta Manager
// Unites VjTasRecorder/VjTasPlayer, VjTasMovieDtmCodec, VjSavestateVerifier,
// and VjSavestateDeltaCompress into a ring-buffered record -> replay ->
// instant rewind -> desync-check supervisor.
// Standalone C++20, zero Win32 header dependency.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "vj_ppc_runtime.hpp"
#include "vj_savestate_delta_compress.hpp"
#include "vj_savestate_verifier.hpp"
#include "vj_tas_movie_dtm_codec.hpp"
#include "vj_tas_replay.hpp"

namespace vj::runtime {

enum class RewindSupervisorMode : uint8_t {
    Idle      = 0u,
    Recording = 1u,
    Replaying = 2u
};

struct RewindMgrConfig {
    std::size_t max_ring_frames        = 300u;
    uint32_t    canary_interval_frames = 25u;
    std::size_t tracked_mem1_bytes     = kGcRamSize;
    uint32_t    verifier_page_bytes    = VjSavestateVerifier::kDefaultPageSizeBytes;
};

struct RewindFrameRecord {
    uint64_t            frame_index = 0ull;
    TasPadFrame         pad_input{};
    PPCContext          ppc_snapshot{};
    uint32_t            mem1_crc32  = 0u;
    bool                has_checkpoint = false;
    SavestateCheckpoint checkpoint{};
};

struct RewindStepResult {
    bool              ok            = false;
    uint64_t          frame_index   = 0ull;
    uint32_t          mem1_crc32    = 0u;
    bool              canary_added  = false;
    TasDtmCanaryCheck canary_check{};
};

class VjTasSavestateRewindMgr {
public:
    explicit VjTasSavestateRewindMgr(RewindMgrConfig cfg = RewindMgrConfig{});

    void reset();

    [[nodiscard]] RewindSupervisorMode mode() const noexcept { return mode_; }
    [[nodiscard]] const RewindMgrConfig& config() const noexcept { return cfg_; }
    [[nodiscard]] uint64_t current_frame() const noexcept { return current_frame_; }
    [[nodiscard]] std::size_t ring_size() const noexcept { return ring_.size(); }

    // Conversion helpers between vj_tas_replay and vj_tas_movie_dtm_codec pad frames.
    [[nodiscard]] static TasDtmPadFrame to_dtm_pad(const TasPadFrame& f) noexcept;
    [[nodiscard]] static TasPadFrame from_dtm_pad(const TasDtmPadFrame& f) noexcept;

    // Begins a deterministic recording session from frame 0 keyframe.
    bool begin_recording(
        const TasMovieMetadata& meta,
        const PPCContext& initial_ctx,
        const Memory& initial_mem);

    // Records 1 frame of input + post-frame MEM1 delta & PPC snapshot into the ring.
    // Pass dirty_ranges as (byte_offset, byte_len) pairs into MEM1, or empty to scan all pages.
    [[nodiscard]] RewindStepResult step_record_frame(
        const TasPadFrame& input,
        const PPCContext& post_ctx,
        const Memory& post_mem,
        std::span<const std::pair<std::size_t, std::size_t>> dirty_ranges = {});

    // Begins deterministic replay from a TasMovie or TasDtmMovie.
    bool begin_replay(
        const TasMovie& movie,
        const PPCContext& initial_ctx,
        const Memory& initial_mem,
        std::vector<TasDtmCanary> canaries = {});

    bool begin_replay_dtm(
        const TasDtmMovie& dtm_movie,
        const PPCContext& initial_ctx,
        const Memory& initial_mem);

    // Reads next replay frame input and captures delta + checks any MEM1 canary at that frame.
    [[nodiscard]] RewindStepResult step_replay_frame(
        TasPadFrame& out_input,
        const PPCContext& post_ctx,
        const Memory& post_mem,
        std::span<const std::pair<std::size_t, std::size_t>> dirty_ranges = {});

    // Instant byte-identical rewind to an earlier captured frame (restores MEM1 + PPCContext).
    bool rewind_to_frame(
        uint64_t target_frame,
        PPCContext& io_ctx,
        Memory& io_mem);

    // Rewinds exactly 1 captured frame step.
    bool rewind_one_step(
        PPCContext& io_ctx,
        Memory& io_mem,
        uint64_t* out_restored_frame = nullptr);

    // Compares live PPCContext + Memory against stored checkpoint for frame_index.
    [[nodiscard]] SavestateDesyncReport check_desync_at_frame(
        uint64_t frame_index,
        const PPCContext& live_ctx,
        const Memory& live_mem) const;

    // Export / persistence via VjTasMovieDtmCodec & VjTasReplay.
    [[nodiscard]] TasDtmMovie export_dtm_movie() const;
    [[nodiscard]] TasDtmStatus save_dtm_file(const std::filesystem::path& path) const;
    [[nodiscard]] static TasDtmDecodeResult load_dtm_file(
        const std::filesystem::path& path,
        const std::string& expected_game_id = {});

    [[nodiscard]] std::vector<uint8_t> export_vjrec_bytes() const;
    [[nodiscard]] const VjTasRecorder& recorder() const noexcept { return recorder_; }
    [[nodiscard]] const VjTasPlayer& player() const noexcept { return player_; }
    [[nodiscard]] SvDeltaStats delta_stats() const noexcept { return delta_.stats(); }
    [[nodiscard]] const std::vector<TasDtmCanary>& canaries() const noexcept { return dtm_movie_.canaries; }

private:
    std::size_t effective_mem1_bytes() const noexcept;
    const RewindFrameRecord* find_ring_record(uint64_t frame_index) const noexcept;
    void trim_ring_above(uint64_t target_frame);

    RewindMgrConfig               cfg_{};
    RewindSupervisorMode          mode_          = RewindSupervisorMode::Idle;
    uint64_t                      current_frame_ = 0ull;
    TasMovieMetadata              meta_{};
    VjTasRecorder                 recorder_{};
    VjTasPlayer                   player_{};
    VjSavestateDeltaCompress      delta_{};
    TasDtmMovie                   dtm_movie_{};
    std::deque<RewindFrameRecord> ring_{};
};

} // namespace vj::runtime
