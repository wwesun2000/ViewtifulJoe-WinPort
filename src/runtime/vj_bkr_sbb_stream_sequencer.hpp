#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room .bkr/.sbb BGM Bank Indexer &
// Slow / Mach Speed / Zoom Pitch Envelope Stream Sequencer
// Standalone C++20, zero <windows.h> dependency, zero copyrighted audio bytes.
// Uses distinct BkrSeq* identifiers to coexist cleanly with
// vj_capcom_audio_bank.hpp, vj_audio_vfx_sync.hpp, and vj_audio_pipeline.hpp.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace vj::runtime {

inline constexpr float kBkrSeqNormalPitch    = 1.00f;
inline constexpr float kBkrSeqSlowPitch      = 0.55f;
inline constexpr float kBkrSeqMachSpeedPitch = 1.45f;
inline constexpr float kBkrSeqZoomPitch      = 0.92f;

enum class BkrSeqCodecKind : uint8_t {
    Pcm16    = 0u,
    DspAdpcm = 1u
};

enum class BkrSeqVfxMode : uint8_t {
    Normal    = 0u,
    Slow      = 1u,
    MachSpeed = 2u,
    Zoom      = 3u
};

struct BkrSeqTrackDescriptor {
    std::string     track_id{};          // Symbolic ID such as "stage00".."stage08"
    uint32_t        bank_index         = 0u;
    uint32_t        subsong_index      = 0u;
    BkrSeqCodecKind codec              = BkrSeqCodecKind::DspAdpcm;
    uint32_t        sample_rate_hz     = 32000u;
    uint8_t         channels           = 2u;
    uint64_t        total_frames       = 0ull;
    uint64_t        loop_start_frame   = 0ull;
    uint64_t        loop_end_frame     = 0ull; // 0 = no loop; else must be > loop_start_frame and <= total_frames
    bool            loop_enabled       = true;
    float           base_gain          = 1.0f;
};

struct BkrSeqBankEntry {
    uint32_t    bank_index   = 0u;
    std::string symbolic_tag{};
    uint32_t    entry_offset = 0u;
    uint32_t    entry_bytes  = 0u;
    uint32_t    track_count  = 0u;
};

struct BkrSeqDeckState {
    bool        active             = false;
    std::string track_id{};
    double      playhead_frame     = 0.0;
    uint64_t    loop_wrap_count    = 0ull;
    float       volume             = 0.0f; // [0.0f .. 1.0f]
    bool        reached_end        = false;
};

struct BkrSeqStepSnapshot {
    BkrSeqDeckState primary{};
    BkrSeqDeckState secondary{};
    BkrSeqVfxMode   vfx_mode           = BkrSeqVfxMode::Normal;
    float           current_pitch      = kBkrSeqNormalPitch;
    float           target_pitch       = kBkrSeqNormalPitch;
    bool            crossfade_active   = false;
    float           crossfade_progress = 1.0f;
    bool            using_fallback     = false;
    uint64_t        total_steps        = 0ull;
};

class VjBkrSbbStreamSequencer {
public:
    VjBkrSbbStreamSequencer();

    void reset();

    // Registers default symbolic stage00..stage08 descriptors (clean-room metadata only).
    void register_default_stage_tracks();

    bool register_bank_entry(const BkrSeqBankEntry& entry);
    bool register_track(const BkrSeqTrackDescriptor& desc);
    [[nodiscard]] const BkrSeqTrackDescriptor* find_track(const std::string& track_id) const noexcept;
    [[nodiscard]] const BkrSeqBankEntry* find_bank(uint32_t bank_index) const noexcept;

    // Starts or crossfades to target track; if missing, enters safe silent fallback without crashing.
    bool play_track(const std::string& track_id, float crossfade_sec = 0.0f);
    void stop();

    // Sets VFX pitch mode (Normal=1.00x, Slow=0.55x, MachSpeed=1.45x, Zoom=0.92x).
    void set_vfx_mode(BkrSeqVfxMode mode) noexcept;
    void set_pitch_slew_rate(float units_per_sec) noexcept;
    [[nodiscard]] static float target_pitch_for_vfx(BkrSeqVfxMode mode) noexcept;

    // Advances sequencer by delta_sec (e.g., 1/60s), updating playhead, loops, crossfade, and pitch envelope.
    BkrSeqStepSnapshot step(float delta_sec);

    [[nodiscard]] BkrSeqStepSnapshot snapshot() const;
    [[nodiscard]] size_t registered_track_count() const noexcept { return tracks_.size(); }
    [[nodiscard]] size_t registered_bank_count() const noexcept { return banks_.size(); }

private:
    void advance_deck(BkrSeqDeckState& deck, float delta_sec, float pitch_ratio);

    std::unordered_map<uint32_t, BkrSeqBankEntry>         banks_{};
    std::unordered_map<std::string, BkrSeqTrackDescriptor> tracks_{};

    BkrSeqDeckState primary_{};
    BkrSeqDeckState secondary_{};
    BkrSeqVfxMode   vfx_mode_           = BkrSeqVfxMode::Normal;
    float           current_pitch_      = kBkrSeqNormalPitch;
    float           target_pitch_       = kBkrSeqNormalPitch;
    float           pitch_slew_per_sec_ = 4.5f;

    bool            crossfade_active_   = false;
    float           crossfade_elapsed_  = 0.0f;
    float           crossfade_duration_ = 0.0f;
    bool            using_fallback_     = false;
    uint64_t        total_steps_        = 0ull;
};

} // namespace vj::runtime
