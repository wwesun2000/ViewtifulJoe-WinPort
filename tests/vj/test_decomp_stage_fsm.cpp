#include "vj_decomp_stage_fsm.hpp"

#include <cassert>
#include <iostream>

using namespace vj::decompiled;

namespace {

void test_episode_catalog_integrity() {
    const auto& catalog = get_episode_catalog();
    assert(catalog.size() == 7u);

    const std::array<uint8_t, 7> expected_scene_counts = {4u, 3u, 3u, 5u, 3u, 5u, 5u};
    const std::array<std::string_view, 7> expected_bgm = {
        "/bgm/stage00.bkr",
        "/bgm/stage01.bkr",
        "/bgm/stage02.bkr",
        "/bgm/stage03.bkr",
        "/bgm/stage04.bkr",
        "/bgm/stage05.bkr",
        "/bgm/stage06.bkr"
    };

    for (uint8_t i = 0u; i < 7u; ++i) {
        const auto& ep = catalog[i];
        assert(ep.episode_number == static_cast<uint8_t>(i + 1u));
        assert(ep.bgm_bank_path == expected_bgm[i]);
        assert(ep.scene_count == expected_scene_counts[i]);
        assert(find_episode_by_number(ep.episode_number) == &ep);
        assert(find_episode(ep.id) == &ep);

        for (uint8_t s = 0u; s < ep.scene_count; ++s) {
            assert(!ep.scenes[s].code.empty());
            assert(!ep.scenes[s].message_bank_path.empty());
            const bool is_last = (static_cast<uint8_t>(s + 1u) == ep.scene_count);
            assert(ep.scenes[s].has_film_gate == !is_last);
            if (is_last) {
                assert(ep.scenes[s].is_boss_encounter);
            }
        }
    }

    assert(catalog[6].climax_bgm_bank_path == "/bgm/stage08.bkr");
    assert(find_episode_by_number(0u) == nullptr);
    assert(find_episode_by_number(8u) == nullptr);
}

void test_clear_rank_thresholds() {
    // Rainbow-V: perfect time, zero damage, zero continues, >= par V-Points
    const auto rainbow = evaluate_episode_clear(
        EpisodeId::Episode1_TheaterAndCity,
        StageClearMetrics{550u, 0u, 4500u, 0u});
    assert(rainbow.time_rank == ClearRank::V);
    assert(rainbow.defense_rank == ClearRank::V);
    assert(rainbow.v_points_rank == ClearRank::V);
    assert(rainbow.overall_rank == ClearRank::RainbowV);
    assert(rainbow.bonus_v_points_awarded == 5000u);
    assert(clear_rank_to_string(rainbow.overall_rank) == "Rainbow-V");

    // V-Rank (not Rainbow-V because defense is A with 2 damage, wait: avg(4+3+4)/3 = 3 -> A;
    // test V-Rank via time=V(4), defense=V(4), v_points=V(4) requires Rainbow-V;
    // test A-Rank boundary: time=A(3), defense=A(3), v_points=A(3)
    const auto rank_a = evaluate_episode_clear(
        EpisodeId::Episode1_TheaterAndCity,
        StageClearMetrics{700u, 3u, 3300u, 0u});
    assert(rank_a.time_rank == ClearRank::A);
    assert(rank_a.defense_rank == ClearRank::A);
    assert(rank_a.v_points_rank == ClearRank::A);
    assert(rank_a.overall_rank == ClearRank::A);
    assert(rank_a.bonus_v_points_awarded == 1500u);

    // B-Rank boundary
    const auto rank_b = evaluate_episode_clear(
        EpisodeId::Episode2_RedHot,
        StageClearMetrics{1000u, 8u, 3500u, 0u});
    assert(rank_b.time_rank == ClearRank::B);
    assert(rank_b.defense_rank == ClearRank::B);
    assert(rank_b.v_points_rank == ClearRank::B);
    assert(rank_b.overall_rank == ClearRank::B);

    // C-Rank boundary
    const auto rank_c = evaluate_episode_clear(
        EpisodeId::Episode3_Undersea,
        StageClearMetrics{1400u, 18u, 2800u, 1u});
    assert(rank_c.time_rank == ClearRank::C);
    assert(rank_c.defense_rank == ClearRank::C);
    assert(rank_c.v_points_rank == ClearRank::C);
    assert(rank_c.overall_rank == ClearRank::C);

    // D-Rank boundary
    const auto rank_d = evaluate_episode_clear(
        EpisodeId::Episode4_Escape,
        StageClearMetrics{2500u, 35u, 500u, 3u});
    assert(rank_d.time_rank == ClearRank::D);
    assert(rank_d.defense_rank == ClearRank::D);
    assert(rank_d.v_points_rank == ClearRank::D);
    assert(rank_d.overall_rank == ClearRank::D);
    assert(rank_d.bonus_v_points_awarded == 0u);

    // Continue cap: even with fast time & high V-Points, using continues prevents Rainbow-V/V
    const auto capped = evaluate_episode_clear(
        EpisodeId::Episode1_TheaterAndCity,
        StageClearMetrics{400u, 0u, 8000u, 1u});
    assert(capped.time_rank == ClearRank::V);
    assert(capped.defense_rank == ClearRank::C);
    assert(capped.v_points_rank == ClearRank::V);
    assert(capped.overall_rank == ClearRank::A);
}

void test_full_7_episode_campaign_and_difficulty_unlocks() {
    StageFsm fsm;

    // Default unlock state: Sweet/Kids/Adult unlocked; V-Rated & Ultra V-Rated locked
    assert(fsm.unlocks().is_unlocked(StageDifficulty::Sweet));
    assert(fsm.unlocks().is_unlocked(StageDifficulty::Kids));
    assert(fsm.unlocks().is_unlocked(StageDifficulty::Adult));
    assert(!fsm.unlocks().is_unlocked(StageDifficulty::VRated));
    assert(!fsm.unlocks().is_unlocked(StageDifficulty::UltraVRated));
    assert(fsm.unlocks().title_layout_mode() == 0u);

    // Locked difficulty cannot start
    assert(!fsm.start_campaign(StageDifficulty::VRated));
    assert(fsm.phase() == StagePhase::Idle);

    // Start Adult campaign from Episode 1 through Episode 7
    assert(fsm.start_campaign(StageDifficulty::Adult, EpisodeId::Episode1_TheaterAndCity));
    uint32_t expected_gates = 0u;

    for (uint8_t ep_num = 1u; ep_num <= 7u; ++ep_num) {
        const auto ep_id = static_cast<EpisodeId>(ep_num);
        const EpisodeDescriptor* ep = find_episode(ep_id);
        assert(ep != nullptr);
        assert(fsm.phase() == StagePhase::EpisodeIntro);
        assert(fsm.current_episode_id() == ep_id);
        assert(fsm.advance_from_intro());

        for (uint8_t s = 0u; s + 1u < ep->scene_count; ++s) {
            assert(fsm.current_scene_index() == s);
            // Cannot complete episode prematurely before final scene
            assert(!fsm.complete_episode(StageClearMetrics{ep->par_time_seconds, 0u, ep->par_v_points, 0u}).has_value());
            assert(fsm.trigger_film_gate());
            assert(fsm.phase() == StagePhase::FilmGateTransition);
            assert(fsm.complete_film_gate_transition());
            ++expected_gates;
        }

        // Now at final boss scene
        assert(fsm.current_scene_index() == static_cast<uint8_t>(ep->scene_count - 1u));
        assert(fsm.phase() == StagePhase::BossEncounter);
        assert(!fsm.trigger_film_gate()); // no film gate after final boss scene

        if (ep_id == EpisodeId::Episode7_FinalBattle) {
            assert(fsm.active_bgm_bank() == "/bgm/stage08.bkr");
        } else {
            assert(fsm.active_bgm_bank() == ep->bgm_bank_path);
        }

        const auto eval = fsm.complete_episode(StageClearMetrics{ep->par_time_seconds, 0u, ep->par_v_points, 0u});
        assert(eval.has_value());
        assert(eval->overall_rank == ClearRank::RainbowV);
        assert(fsm.phase() == StagePhase::EpisodeResult);
        assert(fsm.best_rank_for(ep_id) == ClearRank::RainbowV);
        assert(fsm.unlocks().is_episode_cleared(ep_id));

        assert(fsm.open_inter_episode_shop());
        if (ep_num < 7u) {
            assert(fsm.phase() == StagePhase::InterEpisodeShop);
            assert(fsm.advance_to_next_episode());
        } else {
            assert(fsm.phase() == StagePhase::CampaignComplete);
        }
    }

    assert(fsm.film_gates_crossed() == expected_gates);
    assert(expected_gates == 21u); // (4-1)+(3-1)+(3-1)+(5-1)+(3-1)+(5-1)+(5-1) = 3+2+2+4+2+4+4 = 21
    assert(fsm.unlocks().all_episodes_cleared());

    // Clearing Adult unlocks V-Rated (flag 0x01, layout mode 3)
    assert(fsm.unlocks().is_unlocked(StageDifficulty::VRated));
    assert(!fsm.unlocks().is_unlocked(StageDifficulty::UltraVRated));
    assert(fsm.unlocks().title_layout_mode() == 3u);

    // Clearing Episode 7 on V-Rated unlocks Ultra V-Rated (flags 0x03, layout mode 7)
    assert(fsm.start_campaign(StageDifficulty::VRated, EpisodeId::Episode7_FinalBattle));
    assert(fsm.advance_from_intro());
    for (uint8_t s = 0u; s < 4u; ++s) {
        assert(fsm.trigger_film_gate());
        assert(fsm.complete_film_gate_transition());
    }
    const auto v_eval = fsm.complete_episode(StageClearMetrics{900u, 2u, 12000u, 0u});
    assert(v_eval.has_value());
    assert(fsm.unlocks().is_unlocked(StageDifficulty::UltraVRated));
    assert(fsm.unlocks().title_layout_mode() == 7u);
    assert(difficulty_to_string(StageDifficulty::UltraVRated) == "ULTRA V-RATED");
}

} // namespace

int main() {
    test_episode_catalog_integrity();
    test_clear_rank_thresholds();
    test_full_7_episode_campaign_and_difficulty_unlocks();
    std::cout << "test_decomp_stage_fsm PASSED (3/3 suites)\n";
    return 0;
}
