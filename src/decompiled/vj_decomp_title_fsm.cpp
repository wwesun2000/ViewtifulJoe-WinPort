#include "vj_decomp_title_fsm.hpp"

namespace vj::decompiled {

void TitleFsmDecoder::reset() noexcept {
    has_observed_ = false;
    last_state_ = DecodedTitleFsmState{};
    transitions_.clear();
}

uint32_t TitleFsmDecoder::pack_header_be(
    int8_t major_state,
    int8_t sub_state,
    uint8_t prog_scan_state,
    uint8_t prog_scan_cursor
) noexcept {
    return (static_cast<uint32_t>(static_cast<uint8_t>(major_state)) << 24u) |
           (static_cast<uint32_t>(static_cast<uint8_t>(sub_state)) << 16u) |
           (static_cast<uint32_t>(prog_scan_state) << 8u) |
           static_cast<uint32_t>(prog_scan_cursor);
}

RawTitleCtxHeader TitleFsmDecoder::unpack_header_be(
    uint32_t packed_word_be,
    uint32_t difficulty_unlock_flags
) noexcept {
    RawTitleCtxHeader raw{};
    raw.major_state = static_cast<int8_t>((packed_word_be >> 24u) & 0xFFu);
    raw.sub_state = static_cast<int8_t>((packed_word_be >> 16u) & 0xFFu);
    raw.prog_scan_state = static_cast<uint8_t>((packed_word_be >> 8u) & 0xFFu);
    raw.prog_scan_cursor = static_cast<uint8_t>(packed_word_be & 0xFFu);
    raw.difficulty_unlock_flags = difficulty_unlock_flags;
    return raw;
}

DifficultyUnlockSummary TitleFsmDecoder::decode_difficulty_unlocks(
    uint32_t difficulty_unlock_flags,
    bool include_sweet_mode
) {
    DifficultyUnlockSummary out{};
    out.raw_flags = difficulty_unlock_flags;
    out.sweet_available = include_sweet_mode;
    out.kids_available = true;
    out.adults_available = true;
    out.ultra_v_unlocked = (difficulty_unlock_flags & kUnlockBitUltraVRated) != 0u;
    out.v_rated_unlocked = out.ultra_v_unlocked || ((difficulty_unlock_flags & kUnlockBitVRated) != 0u);

    if (out.ultra_v_unlocked) {
        out.layout_tier = 7u;
    } else if (out.v_rated_unlocked) {
        out.layout_tier = 3u;
    } else {
        out.layout_tier = 0u;
    }

    if (out.sweet_available) {
        out.selectable_options.push_back(TitleDifficultyOption::Sweet);
    }
    out.selectable_options.push_back(TitleDifficultyOption::Kids);
    out.selectable_options.push_back(TitleDifficultyOption::Adults);
    if (out.v_rated_unlocked) {
        out.selectable_options.push_back(TitleDifficultyOption::VRated);
    }
    if (out.ultra_v_unlocked) {
        out.selectable_options.push_back(TitleDifficultyOption::UltraVRated);
    }
    return out;
}

const char* TitleFsmDecoder::stage_name(TitleMajorStage stage) noexcept {
    switch (stage) {
        case TitleMajorStage::BootProgScan:         return "0_boot_prog_scan";
        case TitleMajorStage::TitleDatKickoff:      return "1_title_dat_kickoff";
        case TitleMajorStage::TitleDatWait:         return "2_title_dat_wait";
        case TitleMajorStage::LogoAndIntroMovie:    return "3_logo_and_intro_movie";
        case TitleMajorStage::TitleMenuEntrance:    return "4_title_menu_entrance";
        case TitleMajorStage::TitleMenuInteractive: return "5_title_menu_interactive";
        case TitleMajorStage::DifficultySelect:     return "6_difficulty_select";
        case TitleMajorStage::Unknown:
        default:                                    return "unknown_title_stage";
    }
}

DecodedTitleFsmState TitleFsmDecoder::decode(
    const RawTitleCtxHeader& raw,
    bool include_sweet_mode
) {
    DecodedTitleFsmState out{};
    out.packed_header_be = pack_header_be(
        raw.major_state,
        raw.sub_state,
        raw.prog_scan_state,
        raw.prog_scan_cursor
    );
    out.sub_state = raw.sub_state;
    out.prog_scan_cursor = raw.prog_scan_cursor;

    if (raw.major_state >= 0 && raw.major_state <= 6) {
        out.major_stage = static_cast<TitleMajorStage>(raw.major_state);
    } else {
        out.major_stage = TitleMajorStage::Unknown;
    }

    if (raw.prog_scan_state <= 3u) {
        out.prog_scan = static_cast<ProgScanPromptState>(raw.prog_scan_state);
    } else {
        out.prog_scan = ProgScanPromptState::Unknown;
    }

    switch (raw.title_menu_phase) {
        case 0:  out.menu_phase = TitleMenuPhase::Idle;        break;
        case 1:  out.menu_phase = TitleMenuPhase::FadeIn;      break;
        case 2:  out.menu_phase = TitleMenuPhase::LogoDrop;    break;
        case 9:  out.menu_phase = TitleMenuPhase::ReadyLoop;   break;
        case 10: out.menu_phase = TitleMenuPhase::FastForward; break;
        default: out.menu_phase = TitleMenuPhase::Unknown;     break;
    }

    out.accepting_menu_input =
        (out.major_stage == TitleMajorStage::TitleMenuInteractive && raw.sub_state == 0) ||
        (out.major_stage == TitleMajorStage::DifficultySelect && raw.sub_state >= 1 && raw.sub_state < 6);

    out.difficulty_launching =
        (out.major_stage == TitleMajorStage::DifficultySelect && raw.sub_state >= 6);

    out.unlocks = decode_difficulty_unlocks(raw.difficulty_unlock_flags, include_sweet_mode);
    out.stage_label = stage_name(out.major_stage);
    return out;
}

DecodedTitleFsmState TitleFsmDecoder::decode_packed_word(
    uint32_t packed_word_be,
    uint32_t difficulty_unlock_flags,
    bool include_sweet_mode
) {
    return decode(unpack_header_be(packed_word_be, difficulty_unlock_flags), include_sweet_mode);
}

DecodedTitleFsmState TitleFsmDecoder::observe(const RawTitleCtxHeader& raw, bool include_sweet_mode) {
    const DecodedTitleFsmState cur = decode(raw, include_sweet_mode);
    if (has_observed_ && cur.packed_header_be != last_state_.packed_header_be) {
        TitleFsmTransition tr{};
        tr.from_stage = last_state_.major_stage;
        tr.to_stage = cur.major_stage;
        tr.from_packed_word = last_state_.packed_header_be;
        tr.to_packed_word = cur.packed_header_be;
        tr.is_forward_step = (static_cast<uint8_t>(cur.major_stage) > static_cast<uint8_t>(last_state_.major_stage)) ||
                             (cur.major_stage == last_state_.major_stage && cur.sub_state > last_state_.sub_state);
        transitions_.push_back(tr);
    }
    last_state_ = cur;
    has_observed_ = true;
    return cur;
}

} // namespace vj::decompiled
