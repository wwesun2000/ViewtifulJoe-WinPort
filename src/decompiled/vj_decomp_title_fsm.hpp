#pragma once

// ============================================================================
// Viewtiful Joe WinPort — GVFJ08 Title / Progressive-Scan / Difficulty FSM
// Observer & Strongly-Typed State Decoder (Clean-Room C++20)
// Interprets g_title_ctx (+0x00..+0x3C) and g_sys+0xD4 difficulty unlock flags
// without embedding any raw DOL code. Zero <windows.h> dependency.
// ============================================================================

#include <cstdint>
#include <string>
#include <vector>

namespace vj::decompiled {

enum class TitleMajorStage : uint8_t {
    BootProgScan         = 0u,
    TitleDatKickoff      = 1u,
    TitleDatWait         = 2u,
    LogoAndIntroMovie    = 3u,
    TitleMenuEntrance    = 4u,
    TitleMenuInteractive = 5u,
    DifficultySelect     = 6u,
    Unknown              = 255u
};

enum class ProgScanPromptState : uint8_t {
    Inactive       = 0u,
    PromptVisible  = 1u,
    Confirmed480p  = 2u,
    Confirmed480i  = 3u,
    Unknown        = 255u
};

enum class TitleMenuPhase : uint8_t {
    Idle         = 0u,
    FadeIn       = 1u,
    LogoDrop     = 2u,
    ReadyLoop    = 9u,
    FastForward  = 10u,
    Unknown      = 255u
};

enum class TitleDifficultyOption : uint8_t {
    Sweet       = 0u,
    Kids        = 1u,
    Adults      = 2u,
    VRated      = 3u,
    UltraVRated = 4u
};

struct RawTitleCtxHeader {
    int8_t   major_state             = 0;
    int8_t   sub_state               = 0;
    uint8_t  prog_scan_state         = 0u;
    uint8_t  prog_scan_cursor        = 0u;
    uint8_t  difficulty_cursor_ready = 0u;
    uint32_t prog_scan_timer_frames  = 0u;
    uint32_t intro_frame_counter     = 0u;
    int8_t   title_menu_phase        = 0;
    uint32_t difficulty_unlock_flags = 0u; // Mirrors g_sys+0x00D4 (0x01=V-Rated, 0x02=Ultra V-Rated)
};

struct DifficultyUnlockSummary {
    uint32_t                           raw_flags          = 0u;
    uint8_t                            layout_tier        = 0u; // 0=default, 3=V-Rated, 7=Ultra V-Rated
    bool                               sweet_available    = true;
    bool                               kids_available     = true;
    bool                               adults_available   = true;
    bool                               v_rated_unlocked   = false;
    bool                               ultra_v_unlocked   = false;
    std::vector<TitleDifficultyOption> selectable_options{};
};

struct DecodedTitleFsmState {
    uint32_t                packed_header_be    = 0u; // [major<<24 | sub<<16 | prog<<8 | cursor]
    TitleMajorStage         major_stage         = TitleMajorStage::Unknown;
    int8_t                  sub_state           = 0;
    ProgScanPromptState     prog_scan           = ProgScanPromptState::Inactive;
    uint8_t                 prog_scan_cursor    = 0u;
    TitleMenuPhase          menu_phase          = TitleMenuPhase::Idle;
    bool                    accepting_menu_input = false;
    bool                    difficulty_launching = false;
    DifficultyUnlockSummary unlocks{};
    std::string             stage_label{};
};

struct TitleFsmTransition {
    TitleMajorStage from_stage       = TitleMajorStage::Unknown;
    TitleMajorStage to_stage         = TitleMajorStage::Unknown;
    uint32_t        from_packed_word = 0u;
    uint32_t        to_packed_word   = 0u;
    bool            is_forward_step  = false;
};

class TitleFsmDecoder {
public:
    static constexpr uint32_t kUnlockBitVRated      = 0x01u;
    static constexpr uint32_t kUnlockBitUltraVRated = 0x02u;

    static constexpr uint32_t kStateTitleMenuInteractive = 0x05000000u;
    static constexpr uint32_t kStateDifficultySelectMid  = 0x06030000u;
    static constexpr uint32_t kStateDifficultyConfirmGo  = 0x06060000u;

    TitleFsmDecoder() = default;

    void reset() noexcept;

    [[nodiscard]] static uint32_t pack_header_be(
        int8_t major_state,
        int8_t sub_state,
        uint8_t prog_scan_state,
        uint8_t prog_scan_cursor
    ) noexcept;

    [[nodiscard]] static RawTitleCtxHeader unpack_header_be(
        uint32_t packed_word_be,
        uint32_t difficulty_unlock_flags = 0u
    ) noexcept;

    [[nodiscard]] static DifficultyUnlockSummary decode_difficulty_unlocks(
        uint32_t difficulty_unlock_flags,
        bool include_sweet_mode = true
    );

    [[nodiscard]] static DecodedTitleFsmState decode(
        const RawTitleCtxHeader& raw,
        bool include_sweet_mode = true
    );

    [[nodiscard]] static DecodedTitleFsmState decode_packed_word(
        uint32_t packed_word_be,
        uint32_t difficulty_unlock_flags = 0u,
        bool include_sweet_mode = true
    );

    [[nodiscard]] static const char* stage_name(TitleMajorStage stage) noexcept;

    // Stateful observer: ingests a new header snapshot and records transitions.
    DecodedTitleFsmState observe(const RawTitleCtxHeader& raw, bool include_sweet_mode = true);

    [[nodiscard]] const std::vector<TitleFsmTransition>& transitions() const noexcept { return transitions_; }
    [[nodiscard]] const DecodedTitleFsmState& last_state() const noexcept { return last_state_; }
    [[nodiscard]] bool has_observed() const noexcept { return has_observed_; }

private:
    bool                            has_observed_ = false;
    DecodedTitleFsmState            last_state_{};
    std::vector<TitleFsmTransition> transitions_{};
};

} // namespace vj::decompiled
