#include "vj_decomp_stage3_undersea.hpp"

#include <algorithm>

namespace vj::decompiled {

void VjDecompStage3Undersea::reset() noexcept {
    frame_index_  = 0ull;
    beat_         = Stage3Beat::NotStarted;
    v_points_     = 0u;
    damage_taken_ = 0u;
    oxygen_       = {};
    flood_deck_   = {};
    hulk_         = {};
    gran_bruce_   = {};
}

bool VjDecompStage3Undersea::start_episode() noexcept {
    reset();
    beat_ = Stage3Beat::SubmarineFloodDeck;
    return true;
}

Stage3StepSnapshot VjDecompStage3Undersea::step_frame(const Stage3FrameInput& input) noexcept {
    if (beat_ == Stage3Beat::NotStarted || beat_ == Stage3Beat::EpisodeCleared) {
        return snapshot();
    }
    frame_index_ += 1ull;

    step_oxygen(input);

    switch (beat_) {
        case Stage3Beat::SubmarineFloodDeck: step_flood_deck(input); break;
        case Stage3Beat::HulkCorridorAmbush: step_hulk_ambush(input); break;
        case Stage3Beat::GranBruceBossArena: step_gran_bruce(input); break;
        case Stage3Beat::NotStarted:
        case Stage3Beat::EpisodeCleared:
        default: break;
    }

    return snapshot();
}

void VjDecompStage3Undersea::spawn_gran_bruce_mine() noexcept {
    if (beat_ == Stage3Beat::GranBruceBossArena && !gran_bruce_.defeated) {
        gran_bruce_.mine_available = true;
    }
}

Stage3StepSnapshot VjDecompStage3Undersea::snapshot() const noexcept {
    Stage3StepSnapshot s{};
    s.frame_index  = frame_index_;
    s.beat         = beat_;
    s.v_points     = v_points_;
    s.damage_taken = damage_taken_;
    s.oxygen       = oxygen_;
    s.flood_deck   = flood_deck_;
    s.hulk         = hulk_;
    s.gran_bruce   = gran_bruce_;
    return s;
}

std::string_view VjDecompStage3Undersea::beat_to_string(Stage3Beat beat) noexcept {
    switch (beat) {
        case Stage3Beat::NotStarted:         return "NotStarted";
        case Stage3Beat::SubmarineFloodDeck: return "SubmarineFloodDeck";
        case Stage3Beat::HulkCorridorAmbush: return "HulkCorridorAmbush";
        case Stage3Beat::GranBruceBossArena: return "GranBruceBossArena";
        case Stage3Beat::EpisodeCleared:     return "EpisodeCleared";
        default:                             return "Unknown";
    }
}

void VjDecompStage3Undersea::step_oxygen(const Stage3FrameInput& input) noexcept {
    const float drain = input.slow_active ? kSlowOxygenDrainPerFrame : kNormalOxygenDrainPerFrame;
    oxygen_.last_drain_rate = drain;
    oxygen_.air_gauge = std::max<float>(0.0f, oxygen_.air_gauge - drain);

    if (input.collect_air_bubble) {
        oxygen_.air_gauge = std::min<float>(100.0f, oxygen_.air_gauge + kBubbleAirRefill);
        oxygen_.bubbles_collected += 1u;
        v_points_ += 100u;
    }

    if (oxygen_.air_gauge <= 0.0f) {
        oxygen_.suffocation_ticks += 1u;
        damage_taken_ += 5u;
    }
}

void VjDecompStage3Undersea::step_flood_deck(const Stage3FrameInput& input) noexcept {
    const float pressure_step = input.slow_active ? 0.10f : 0.40f;
    flood_deck_.hull_pressure_bar += pressure_step;

    if (input.seal_bulkhead_input && (input.slow_active || input.mach_speed_active)) {
        flood_deck_.bulkheads_sealed += 1u;
        v_points_ += 400u;
    }
    if (flood_deck_.bulkheads_sealed >= kRequiredBulkheads) {
        flood_deck_.lockout_cleared = true;
        beat_ = Stage3Beat::HulkCorridorAmbush;
        hulk_.engaged = true;
    }
}

void VjDecompStage3Undersea::step_hulk_ambush(const Stage3FrameInput& input) noexcept {
    hulk_.engaged = true;
    if (input.strike_pressed) {
        const float dmg = input.slow_active ? (input.zoom_active ? 100.0f : 70.0f) : 40.0f;
        hulk_.hp = std::max<float>(0.0f, hulk_.hp - dmg);
        v_points_ += input.slow_active ? 250u : 120u;
    } else if (!input.dodge_pressed) {
        damage_taken_ += 10u;
    }

    if (hulk_.hp <= 0.0f) {
        hulk_.defeated = true;
        v_points_ += 600u;
        beat_ = Stage3Beat::GranBruceBossArena;
        gran_bruce_.engaged = true;
    }
}

void VjDecompStage3Undersea::step_gran_bruce(const Stage3FrameInput& input) noexcept {
    gran_bruce_.engaged = true;

    if (gran_bruce_.mine_available && input.slow_active && input.strike_pressed) {
        gran_bruce_.mine_available = false;
        gran_bruce_.mine_counters += 1u;
        const float dmg = input.zoom_active ? 180.0f : 140.0f;
        gran_bruce_.hp = std::max<float>(0.0f, gran_bruce_.hp - dmg);
        v_points_ += 600u;
    } else if (input.strike_pressed) {
        const float dmg = input.slow_active ? 90.0f : 45.0f;
        gran_bruce_.hp = std::max<float>(0.0f, gran_bruce_.hp - dmg);
        v_points_ += 200u;
    }

    if (gran_bruce_.hp <= 0.0f) {
        gran_bruce_.defeated = true;
        v_points_ += 1500u;
        beat_ = Stage3Beat::EpisodeCleared;
    }
}

} // namespace vj::decompiled
