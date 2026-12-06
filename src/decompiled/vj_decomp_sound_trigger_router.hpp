#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Gameplay Event -> Audio SE / Voice / BGM Pitch Router
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct SndTrig* identifiers to coexist cleanly with
// vj_decomp_vfx_combat_sim.hpp and vj_audio_vfx_sync.hpp.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace vj::decompiled {

enum class SndTrigCue : uint8_t {
    Henshin          = 0u,
    SlowEnter        = 1u,
    MachIgnite       = 2u,
    ZoomStrike       = 3u,
    DodgeSkull       = 4u,
    BossStun         = 5u,
    CalloutViewtiful = 6u,
    MenuConfirm      = 7u
};

inline constexpr size_t kSndTrigCueCount = 8u;

enum class SndTrigBus : uint8_t {
    Se    = 0u,
    Voice = 1u,
    Ui    = 2u
};

enum class SndTrigVfxPitchMode : uint8_t {
    Normal    = 0u,
    Slow      = 1u,
    MachSpeed = 2u
};

struct SndTrigCommand {
    uint64_t   frame_index  = 0ull;
    SndTrigCue cue          = SndTrigCue::MenuConfirm;
    SndTrigBus bus          = SndTrigBus::Se;
    uint8_t    priority     = 0u; // Higher = more urgent
    float      pitch_ratio  = 1.0f;
    float      gain_linear  = 1.0f;
    float      bgm_pitch    = 1.0f;
    float      bgm_lpf_hz   = 16000.0f;
};

struct SndTrigStats {
    uint64_t total_submitted     = 0ull;
    uint64_t total_emitted       = 0ull;
    uint64_t deduped_same_frame  = 0ull;
    uint64_t suppressed_cooldown = 0ull;
    uint64_t dropped_voice_cap   = 0ull;
};

class VjDecompSoundTriggerRouter {
public:
    static constexpr size_t kDefaultMaxCuesPerFrame = 4u;

    explicit VjDecompSoundTriggerRouter(size_t max_cues_per_frame = kDefaultMaxCuesPerFrame) noexcept;

    void reset() noexcept;
    void set_cue_cooldown_frames(SndTrigCue cue, uint32_t cooldown_frames) noexcept;
    void set_vfx_pitch_mode(SndTrigVfxPitchMode mode) noexcept { vfx_mode_ = mode; }
    [[nodiscard]] SndTrigVfxPitchMode vfx_pitch_mode() const noexcept { return vfx_mode_; }

    // Submits a gameplay cue for the current frame (deduplicated per frame & cooldown-guarded).
    bool submit_cue(SndTrigCue cue, float gain_scale = 1.0f);

    // Flushes the current frame's pending cues sorted by descending priority, capped by max_cues_per_frame_.
    [[nodiscard]] std::vector<SndTrigCommand> flush_frame();

    [[nodiscard]] uint64_t current_frame() const noexcept { return frame_index_; }
    [[nodiscard]] SndTrigStats stats() const noexcept { return stats_; }

    [[nodiscard]] static uint8_t default_priority(SndTrigCue cue) noexcept;
    [[nodiscard]] static SndTrigBus default_bus(SndTrigCue cue) noexcept;
    [[nodiscard]] static std::string_view cue_to_string(SndTrigCue cue) noexcept;

private:
    struct PendingEntry {
        SndTrigCue cue        = SndTrigCue::MenuConfirm;
        float      gain_scale = 1.0f;
    };

    float resolve_cue_pitch(SndTrigCue cue) const noexcept;
    float resolve_bgm_pitch() const noexcept;
    float resolve_bgm_lpf_hz() const noexcept;

    size_t                                 max_cues_per_frame_ = kDefaultMaxCuesPerFrame;
    uint64_t                               frame_index_        = 0ull;
    SndTrigVfxPitchMode                    vfx_mode_           = SndTrigVfxPitchMode::Normal;
    std::array<uint32_t, kSndTrigCueCount> cooldown_frames_{};
    std::array<uint64_t, kSndTrigCueCount> last_emitted_frame_{};
    std::array<bool, kSndTrigCueCount>     has_emitted_{};
    std::array<bool, kSndTrigCueCount>     submitted_this_frame_{};
    std::vector<PendingEntry>              pending_;
    SndTrigStats                           stats_{};
};

} // namespace vj::decompiled
