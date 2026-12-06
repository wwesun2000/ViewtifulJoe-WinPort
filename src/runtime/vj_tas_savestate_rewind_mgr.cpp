#include "vj_tas_savestate_rewind_mgr.hpp"

#include <algorithm>
#include <utility>

namespace vj::runtime {

VjTasSavestateRewindMgr::VjTasSavestateRewindMgr(RewindMgrConfig cfg)
    : cfg_(cfg) {
    if (cfg_.max_ring_frames < 2u) {
        cfg_.max_ring_frames = 2u;
    }
    if (cfg_.tracked_mem1_bytes < kSvDeltaPageSize) {
        cfg_.tracked_mem1_bytes = kSvDeltaPageSize;
    }
    if (cfg_.tracked_mem1_bytes > kGcRamSize) {
        cfg_.tracked_mem1_bytes = kGcRamSize;
    }
    if (cfg_.verifier_page_bytes == 0u) {
        cfg_.verifier_page_bytes = VjSavestateVerifier::kDefaultPageSizeBytes;
    }
    reset();
}

void VjTasSavestateRewindMgr::reset() {
    mode_          = RewindSupervisorMode::Idle;
    current_frame_ = 0ull;
    meta_          = TasMovieMetadata{};
    recorder_      = VjTasRecorder{};
    player_.reset();
    delta_.reset(effective_mem1_bytes());
    dtm_movie_     = TasDtmMovie{};
    ring_.clear();
}

std::size_t VjTasSavestateRewindMgr::effective_mem1_bytes() const noexcept {
    return std::clamp<std::size_t>(cfg_.tracked_mem1_bytes, kSvDeltaPageSize, kGcRamSize);
}

TasDtmPadFrame VjTasSavestateRewindMgr::to_dtm_pad(const TasPadFrame& f) noexcept {
    TasDtmPadFrame out{};
    out.buttons   = f.buttons;
    out.stick_x   = f.stick_x;
    out.stick_y   = f.stick_y;
    out.c_stick_x = f.c_x;
    out.c_stick_y = f.c_y;
    out.trigger_l = f.l_trigger;
    out.trigger_r = f.r_trigger;
    return out;
}

TasPadFrame VjTasSavestateRewindMgr::from_dtm_pad(const TasDtmPadFrame& f) noexcept {
    TasPadFrame out{};
    out.buttons   = f.buttons;
    out.l_trigger = f.trigger_l;
    out.r_trigger = f.trigger_r;
    out.stick_x   = f.stick_x;
    out.stick_y   = f.stick_y;
    out.c_x       = f.c_stick_x;
    out.c_y       = f.c_stick_y;
    return out;
}

bool VjTasSavestateRewindMgr::begin_recording(
    const TasMovieMetadata& meta,
    const PPCContext& initial_ctx,
    const Memory& initial_mem) {
    reset();
    meta_ = meta;
    recorder_.begin(meta);

    dtm_movie_.game_id    = meta.game_id.empty() ? "GVFJ08" : meta.game_id;
    dtm_movie_.start_seed = static_cast<uint64_t>(meta.seed);
    dtm_movie_.frames.clear();
    dtm_movie_.canaries.clear();

    const std::size_t mem_len = effective_mem1_bytes();
    const std::span<const uint8_t> mem_span(initial_mem.raw_ram(), mem_len);
    if (!delta_.capture_keyframe(0ull, mem_span)) {
        return false;
    }

    const uint32_t crc0 = VjTasMovieDtmCodec::compute_crc32(mem_span);
    dtm_movie_.canaries.push_back(TasDtmCanary{0u, crc0});

    RewindFrameRecord rec0{};
    rec0.frame_index    = 0ull;
    rec0.ppc_snapshot   = initial_ctx;
    rec0.mem1_crc32     = crc0;
    rec0.has_checkpoint = true;
    rec0.checkpoint     = VjSavestateVerifier::capture_checkpoint(0ull, initial_ctx, initial_mem, cfg_.verifier_page_bytes);
    ring_.push_back(std::move(rec0));

    current_frame_ = 0ull;
    mode_          = RewindSupervisorMode::Recording;
    return true;
}

RewindStepResult VjTasSavestateRewindMgr::step_record_frame(
    const TasPadFrame& input,
    const PPCContext& post_ctx,
    const Memory& post_mem,
    std::span<const std::pair<std::size_t, std::size_t>> dirty_ranges) {
    RewindStepResult res{};
    if (mode_ != RewindSupervisorMode::Recording) {
        return res;
    }

    const uint64_t next_frame = current_frame_ + 1ull;
    const std::size_t mem_len = effective_mem1_bytes();
    const std::span<const uint8_t> mem_span(post_mem.raw_ram(), mem_len);

    delta_.clear_dirty_flags();
    const bool scan_all = dirty_ranges.empty();
    for (const auto& [off, len] : dirty_ranges) {
        if (off < mem_len && len > 0u) {
            const std::size_t clamped_len = std::min<std::size_t>(len, mem_len - off);
            delta_.mark_dirty_range(off, clamped_len);
        }
    }

    if (!delta_.capture_delta(next_frame, mem_span, scan_all)) {
        return res;
    }

    recorder_.record_frame(input);
    dtm_movie_.frames.push_back(to_dtm_pad(input));

    const uint32_t crc = VjTasMovieDtmCodec::compute_crc32(mem_span);
    const bool is_canary = (cfg_.canary_interval_frames > 0u) &&
                           ((next_frame % static_cast<uint64_t>(cfg_.canary_interval_frames)) == 0ull);
    if (is_canary) {
        dtm_movie_.canaries.push_back(TasDtmCanary{static_cast<uint32_t>(next_frame), crc});
        res.canary_added = true;
    }

    RewindFrameRecord rec{};
    rec.frame_index    = next_frame;
    rec.pad_input      = input;
    rec.ppc_snapshot   = post_ctx;
    rec.mem1_crc32     = crc;
    rec.has_checkpoint = is_canary;
    if (is_canary) {
        rec.checkpoint = VjSavestateVerifier::capture_checkpoint(next_frame, post_ctx, post_mem, cfg_.verifier_page_bytes);
    }
    ring_.push_back(std::move(rec));
    while (ring_.size() > cfg_.max_ring_frames) {
        ring_.pop_front();
    }

    current_frame_  = next_frame;
    res.ok          = true;
    res.frame_index = next_frame;
    res.mem1_crc32  = crc;
    return res;
}

bool VjTasSavestateRewindMgr::begin_replay(
    const TasMovie& movie,
    const PPCContext& initial_ctx,
    const Memory& initial_mem,
    std::vector<TasDtmCanary> canaries) {
    reset();
    if (!player_.load_movie(movie)) {
        return false;
    }

    meta_                 = movie.meta;
    dtm_movie_.game_id    = movie.meta.game_id.empty() ? "GVFJ08" : movie.meta.game_id;
    dtm_movie_.start_seed = static_cast<uint64_t>(movie.meta.seed);
    dtm_movie_.canaries   = std::move(canaries);
    dtm_movie_.frames.clear();

    const std::size_t mem_len = effective_mem1_bytes();
    const std::span<const uint8_t> mem_span(initial_mem.raw_ram(), mem_len);
    if (!delta_.capture_keyframe(0ull, mem_span)) {
        return false;
    }

    RewindFrameRecord rec0{};
    rec0.frame_index    = 0ull;
    rec0.ppc_snapshot   = initial_ctx;
    rec0.mem1_crc32     = VjTasMovieDtmCodec::compute_crc32(mem_span);
    rec0.has_checkpoint = true;
    rec0.checkpoint     = VjSavestateVerifier::capture_checkpoint(0ull, initial_ctx, initial_mem, cfg_.verifier_page_bytes);
    ring_.push_back(std::move(rec0));

    current_frame_ = 0ull;
    mode_          = RewindSupervisorMode::Replaying;
    return true;
}

bool VjTasSavestateRewindMgr::begin_replay_dtm(
    const TasDtmMovie& dtm_movie,
    const PPCContext& initial_ctx,
    const Memory& initial_mem) {
    VjTasRecorder tmp_rec;
    TasMovieMetadata m{};
    m.game_id = dtm_movie.game_id.empty() ? "GVFJ08" : dtm_movie.game_id;
    m.seed    = static_cast<uint32_t>(dtm_movie.start_seed & 0xFFFFFFFFull);
    tmp_rec.begin(m);
    for (const auto& f : dtm_movie.frames) {
        tmp_rec.record_frame(from_dtm_pad(f));
    }
    return begin_replay(tmp_rec.movie(), initial_ctx, initial_mem, dtm_movie.canaries);
}

RewindStepResult VjTasSavestateRewindMgr::step_replay_frame(
    TasPadFrame& out_input,
    const PPCContext& post_ctx,
    const Memory& post_mem,
    std::span<const std::pair<std::size_t, std::size_t>> dirty_ranges) {
    RewindStepResult res{};
    if (mode_ != RewindSupervisorMode::Replaying) {
        return res;
    }

    uint32_t played_idx = 0u;
    if (!player_.next_frame(out_input, played_idx)) {
        return res;
    }

    const uint64_t next_frame = current_frame_ + 1ull;
    const std::size_t mem_len = effective_mem1_bytes();
    const std::span<const uint8_t> mem_span(post_mem.raw_ram(), mem_len);

    delta_.clear_dirty_flags();
    const bool scan_all = dirty_ranges.empty();
    for (const auto& [off, len] : dirty_ranges) {
        if (off < mem_len && len > 0u) {
            const std::size_t clamped_len = std::min<std::size_t>(len, mem_len - off);
            delta_.mark_dirty_range(off, clamped_len);
        }
    }

    if (!delta_.capture_delta(next_frame, mem_span, scan_all)) {
        return res;
    }

    const uint32_t crc = VjTasMovieDtmCodec::compute_crc32(mem_span);
    res.canary_check = VjTasMovieDtmCodec::verify_canary(
        dtm_movie_, static_cast<uint32_t>(next_frame), crc);

    RewindFrameRecord rec{};
    rec.frame_index    = next_frame;
    rec.pad_input      = out_input;
    rec.ppc_snapshot   = post_ctx;
    rec.mem1_crc32     = crc;
    rec.has_checkpoint = res.canary_check.has_canary;
    if (rec.has_checkpoint) {
        rec.checkpoint = VjSavestateVerifier::capture_checkpoint(next_frame, post_ctx, post_mem, cfg_.verifier_page_bytes);
    }
    ring_.push_back(std::move(rec));
    while (ring_.size() > cfg_.max_ring_frames) {
        ring_.pop_front();
    }

    current_frame_  = next_frame;
    res.ok          = true;
    res.frame_index = next_frame;
    res.mem1_crc32  = crc;
    return res;
}

bool VjTasSavestateRewindMgr::rewind_to_frame(
    uint64_t target_frame,
    PPCContext& io_ctx,
    Memory& io_mem) {
    if (mode_ == RewindSupervisorMode::Idle || target_frame > current_frame_) {
        return false;
    }
    const RewindFrameRecord* target_rec = find_ring_record(target_frame);
    if (target_rec == nullptr) {
        return false;
    }

    const std::size_t mem_len = effective_mem1_bytes();
    const std::span<uint8_t> live_mem(io_mem.raw_ram(), mem_len);
    if (!delta_.rewind_to_frame(target_frame, live_mem)) {
        return false;
    }

    io_ctx = target_rec->ppc_snapshot;
    trim_ring_above(target_frame);
    current_frame_ = target_frame;

    if (mode_ == RewindSupervisorMode::Recording) {
        if (dtm_movie_.frames.size() > static_cast<std::size_t>(target_frame)) {
            dtm_movie_.frames.resize(static_cast<std::size_t>(target_frame));
        }
        dtm_movie_.canaries.erase(
            std::remove_if(dtm_movie_.canaries.begin(), dtm_movie_.canaries.end(),
                           [target_frame](const TasDtmCanary& c) {
                               return static_cast<uint64_t>(c.frame_index) > target_frame;
                           }),
            dtm_movie_.canaries.end());

        // Rebuild RLE recorder to match trimmed DTM frame stream cleanly.
        recorder_.begin(meta_);
        for (const auto& f : dtm_movie_.frames) {
            recorder_.record_frame(from_dtm_pad(f));
        }
    } else if (mode_ == RewindSupervisorMode::Replaying) {
        (void)player_.seek(static_cast<uint32_t>(target_frame));
    }

    return true;
}

bool VjTasSavestateRewindMgr::rewind_one_step(
    PPCContext& io_ctx,
    Memory& io_mem,
    uint64_t* out_restored_frame) {
    if (current_frame_ == 0ull) {
        return false;
    }
    const uint64_t target = current_frame_ - 1ull;
    if (!rewind_to_frame(target, io_ctx, io_mem)) {
        return false;
    }
    if (out_restored_frame != nullptr) {
        *out_restored_frame = target;
    }
    return true;
}

SavestateDesyncReport VjTasSavestateRewindMgr::check_desync_at_frame(
    uint64_t frame_index,
    const PPCContext& live_ctx,
    const Memory& live_mem) const {
    const RewindFrameRecord* rec = find_ring_record(frame_index);
    const SavestateCheckpoint live_cp =
        VjSavestateVerifier::capture_checkpoint(frame_index, live_ctx, live_mem, cfg_.verifier_page_bytes);
    if (rec == nullptr || !rec->has_checkpoint) {
        SavestateDesyncReport r{};
        r.identical      = false;
        r.frame_a        = frame_index;
        r.frame_b        = frame_index;
        r.frame_mismatch = true;
        r.mismatched_subsystems.push_back("missing_reference_checkpoint");
        return r;
    }
    return VjSavestateVerifier::compare_checkpoints(rec->checkpoint, live_cp);
}

TasDtmMovie VjTasSavestateRewindMgr::export_dtm_movie() const {
    return dtm_movie_;
}

TasDtmStatus VjTasSavestateRewindMgr::save_dtm_file(const std::filesystem::path& path) const {
    return VjTasMovieDtmCodec::save_to_file(path, dtm_movie_);
}

TasDtmDecodeResult VjTasSavestateRewindMgr::load_dtm_file(
    const std::filesystem::path& path,
    const std::string& expected_game_id) {
    return VjTasMovieDtmCodec::load_from_file(path, expected_game_id);
}

std::vector<uint8_t> VjTasSavestateRewindMgr::export_vjrec_bytes() const {
    return serialize_vjrec(recorder_.movie());
}

const RewindFrameRecord* VjTasSavestateRewindMgr::find_ring_record(uint64_t frame_index) const noexcept {
    for (auto it = ring_.rbegin(); it != ring_.rend(); ++it) {
        if (it->frame_index == frame_index) {
            return &(*it);
        }
    }
    return nullptr;
}

void VjTasSavestateRewindMgr::trim_ring_above(uint64_t target_frame) {
    while (!ring_.empty() && ring_.back().frame_index > target_frame) {
        ring_.pop_back();
    }
}

} // namespace vj::runtime
