#include "vj_decomp_boss_frame_data_table.hpp"

#include <algorithm>
#include <cmath>

namespace vj::decompiled {

namespace {

constexpr std::array<BossFrameProfile, kBossRosterCount> kBossProfiles = {{
    {
        BossRosterId::Chopper,
        EpisodeId::Episode1_TheaterAndCity,
        "chopper",
        "Chopper",
        240,
        2u,
        BossArmorType::MetallicShell,
        1u,
        BossElementWeakness::SlowImpact,
        1.50f,
        2u,
        {{
            {"RotorDive",      24u, 10u, 32u, 110u, 10, true, true},
            {"MissileVolley",  28u, 12u, 26u,  95u, 12, true, true},
            {}
        }}
    },
    {
        BossRosterId::CharlesIII,
        EpisodeId::Episode2_RedHot,
        "charles_iii",
        "Charles III",
        300,
        3u,
        BossArmorType::None,
        0u,
        BossElementWeakness::MachIgnition,
        1.60f,
        2u,
        {{
            {"BatDive",        22u,  9u, 28u, 105u, 12, true, true},
            {"CeilingHang",    26u, 14u, 30u, 120u, 14, true, true},
            {}
        }}
    },
    {
        BossRosterId::HulkDavidson,
        EpisodeId::Episode3_Undersea,
        "hulk_davidson",
        "Hulk Davidson",
        420,
        3u,
        BossArmorType::MetallicShell,
        2u,
        BossElementWeakness::SlowImpact,
        1.65f,
        3u,
        {{
            {"AxeSweep",       24u, 10u, 30u, 100u, 16, true, true},
            {"WallCharge",     20u, 16u, 36u, 130u, 18, true, true},
            {"RocketBarrage",  26u, 12u, 28u, 115u, 15, true, true}
        }}
    },
    {
        BossRosterId::GranBruce,
        EpisodeId::Episode4_Escape,
        "gran_bruce",
        "Gran Bruce",
        450,
        3u,
        BossArmorType::None,
        0u,
        BossElementWeakness::ShockingPink,
        1.70f,
        2u,
        {{
            {"UnderwaterDash", 20u, 12u, 26u, 100u, 16, true, true},
            {"SeaMineDrop",    24u, 10u, 30u, 125u, 18, true, true},
            {}
        }}
    },
    {
        BossRosterId::AnotherJoe,
        EpisodeId::Episode4_Escape,
        "another_joe",
        "Another Joe",
        500,
        4u,
        BossArmorType::ShadowClones,
        static_cast<uint8_t>(kBossAct2CloneSlotCount),
        BossElementWeakness::ZoomCounter,
        1.55f,
        2u,
        {{
            {"CloneRush",      18u, 10u, 24u,  95u, 18, true, true},
            {"SixCannonLock",  24u, 14u, 28u, 110u, 22, true, true},
            {}
        }}
    },
    {
        BossRosterId::FireLeo,
        EpisodeId::Episode5_Thunderboy,
        "fire_leo",
        "Fire Leo",
        600,
        5u,
        BossArmorType::FlameRings,
        static_cast<uint8_t>(kBossAct2FireLeoMaxRings),
        BossElementWeakness::MachIgnition,
        1.75f,
        3u,
        {{
            {"FlameClawCombo", 16u, 10u, 22u,  85u, 20, true, false},
            {"MagmaBurst",     22u, 14u, 26u, 100u, 24, true, false},
            {"MeteorSpin",     18u, 12u, 24u,  95u, 22, true, true}
        }}
    },
    {
        BossRosterId::DarkAlastor,
        EpisodeId::Episode6_MagnificentFive,
        "dark_alastor",
        "Dark Alastor",
        560,
        4u,
        BossArmorType::LightningCockpit,
        2u,
        BossElementWeakness::ZoomCounter,
        1.50f,
        3u,
        {{
            {"BladeMidnight",  15u,  8u, 20u,  80u, 20, true, false},
            {"VortexDash",     17u, 10u, 22u,  90u, 22, true, true},
            {"AirRaidSlash",   19u, 11u, 24u,  85u, 21, true, true}
        }}
    },
    {
        BossRosterId::KingBlue,
        EpisodeId::Episode7_FinalBattle,
        "king_blue",
        "King Blue",
        720,
        5u,
        BossArmorType::LightningCockpit,
        3u,
        BossElementWeakness::LightningReflect,
        1.80f,
        3u,
        {{
            {"ThunderPillar",  22u, 14u, 28u, 105u, 24, true, false},
            {"HomingBarrier",  24u, 12u, 26u, 115u, 26, true, false},
            {"GigaCharge",     20u, 16u, 32u, 120u, 30, true, true}
        }}
    }
}};

uint16_t scale_frames_inverse(uint16_t base_frames, float speed_scalar, uint16_t floor_frames) noexcept {
    const float raw = static_cast<float>(base_frames) / std::max<float>(speed_scalar, 0.25f);
    const int32_t rounded = static_cast<int32_t>(std::lround(raw));
    const int32_t clamped = std::max<int32_t>(static_cast<int32_t>(floor_frames), rounded);
    return static_cast<uint16_t>(clamped);
}

uint16_t scale_frames_direct(uint16_t base_frames, float scalar, uint16_t floor_frames) noexcept {
    const float raw = static_cast<float>(base_frames) * std::max<float>(scalar, 0.25f);
    const int32_t rounded = static_cast<int32_t>(std::lround(raw));
    const int32_t clamped = std::max<int32_t>(static_cast<int32_t>(floor_frames), rounded);
    return static_cast<uint16_t>(clamped);
}

} // namespace

const std::array<BossFrameProfile, kBossRosterCount>& VjDecompBossFrameDataTable::all_profiles() noexcept {
    return kBossProfiles;
}

const BossFrameProfile* VjDecompBossFrameDataTable::find_profile(BossRosterId id) noexcept {
    const auto idx = static_cast<size_t>(id);
    if (idx >= kBossProfiles.size()) {
        return nullptr;
    }
    return &kBossProfiles[idx];
}

const BossFrameProfile* VjDecompBossFrameDataTable::find_profile_by_slug(std::string_view slug) noexcept {
    for (const BossFrameProfile& p : kBossProfiles) {
        if (p.slug == slug) {
            return &p;
        }
    }
    return nullptr;
}

BossDifficultyScalar VjDecompBossFrameDataTable::difficulty_scalar(StageDifficulty difficulty) noexcept {
    switch (difficulty) {
        case StageDifficulty::Sweet:
            return {StageDifficulty::Sweet,       0.70f, 0.60f, 0.85f, 1.35f, true,  true};
        case StageDifficulty::Kids:
            return {StageDifficulty::Kids,        0.85f, 0.80f, 0.92f, 1.15f, true,  true};
        case StageDifficulty::Adult:
            return {StageDifficulty::Adult,       1.00f, 1.00f, 1.00f, 1.00f, true,  false};
        case StageDifficulty::VRated:
            return {StageDifficulty::VRated,      1.30f, 1.35f, 1.15f, 0.80f, true,  false};
        case StageDifficulty::UltraVRated:
            return {StageDifficulty::UltraVRated, 1.65f, 1.85f, 1.30f, 0.65f, false, false};
        default:
            return {StageDifficulty::Adult,       1.00f, 1.00f, 1.00f, 1.00f, true,  false};
    }
}

BossScaledEncounter VjDecompBossFrameDataTable::build_scaled_encounter(
    BossRosterId id,
    StageDifficulty difficulty
) {
    BossScaledEncounter out{};
    out.id = id;
    out.difficulty = difficulty;

    const BossFrameProfile* profile = find_profile(id);
    if (profile == nullptr) {
        return out;
    }

    const BossDifficultyScalar sc = difficulty_scalar(difficulty);
    out.display_name = profile->display_name;
    out.scaled_hp = static_cast<int32_t>(std::lround(static_cast<float>(profile->base_hp) * sc.hp_scalar));
    out.hp_bars = profile->hp_bars;
    out.armor_type = profile->armor_type;
    out.armor_layers = profile->armor_layers;
    out.primary_weakness = profile->primary_weakness;
    out.weakness_damage_mult = profile->weakness_damage_mult;
    out.skull_telegraph_enabled = sc.show_skull_telegraph;

    out.scaled_moves.reserve(profile->move_count);
    for (uint8_t i = 0u; i < profile->move_count && i < kBossMaxSignatureMoves; ++i) {
        const BossMoveFrameWindow& src = profile->moves[i];
        BossMoveFrameWindow dst = src;
        dst.startup_frames = scale_frames_inverse(src.startup_frames, sc.speed_scalar, 6u);
        dst.active_frames = src.active_frames;
        dst.recovery_frames = scale_frames_inverse(src.recovery_frames, sc.speed_scalar, 10u);
        dst.stun_window_frames = scale_frames_direct(src.stun_window_frames, sc.stun_duration_scalar, 30u);
        dst.base_damage = std::max<int32_t>(
            1,
            static_cast<int32_t>(std::lround(static_cast<float>(src.base_damage) * sc.damage_scalar))
        );
        // Ultra V-Rated strictly removes all skull attack telegraphs.
        dst.has_skull_telegraph = sc.show_skull_telegraph && src.has_skull_telegraph;
        out.scaled_moves.push_back(dst);
    }

    return out;
}

int32_t VjDecompBossFrameDataTable::compute_hit_damage(
    BossRosterId id,
    StageDifficulty difficulty,
    int32_t player_base_damage,
    BossElementWeakness applied_element,
    bool armor_broken
) noexcept {
    if (player_base_damage <= 0) {
        return 0;
    }
    const BossFrameProfile* profile = find_profile(id);
    if (profile == nullptr) {
        return 0;
    }

    float mult = 1.0f;
    if (profile->armor_type != BossArmorType::None && !armor_broken) {
        // Armored state heavily mitigates non-weakness strikes; FlameRings block direct damage.
        if (profile->armor_type == BossArmorType::FlameRings &&
            applied_element != profile->primary_weakness) {
            return 0;
        }
        mult *= 0.35f;
    } else if (armor_broken && profile->armor_type != BossArmorType::None) {
        mult *= 1.25f;
    }

    if (applied_element != BossElementWeakness::None &&
        applied_element == profile->primary_weakness) {
        mult *= profile->weakness_damage_mult;
    }

    // Higher difficulties slightly reduce raw chip efficiency on Ultra V-Rated.
    if (difficulty == StageDifficulty::UltraVRated) {
        mult *= 0.90f;
    }

    const int32_t dmg = static_cast<int32_t>(std::lround(static_cast<float>(player_base_damage) * mult));
    return std::max<int32_t>(1, dmg);
}

std::string_view VjDecompBossFrameDataTable::weakness_to_string(BossElementWeakness w) noexcept {
    switch (w) {
        case BossElementWeakness::SlowImpact:       return "SlowImpact";
        case BossElementWeakness::MachIgnition:     return "MachIgnition";
        case BossElementWeakness::ZoomCounter:      return "ZoomCounter";
        case BossElementWeakness::ShockingPink:     return "ShockingPink";
        case BossElementWeakness::LightningReflect: return "LightningReflect";
        case BossElementWeakness::None:
        default:                                    return "None";
    }
}

std::string_view VjDecompBossFrameDataTable::armor_to_string(BossArmorType a) noexcept {
    switch (a) {
        case BossArmorType::MetallicShell:    return "MetallicShell";
        case BossArmorType::FlameRings:       return "FlameRings";
        case BossArmorType::ShadowClones:     return "ShadowClones";
        case BossArmorType::LightningCockpit: return "LightningCockpit";
        case BossArmorType::None:
        default:                              return "None";
    }
}

} // namespace vj::decompiled
