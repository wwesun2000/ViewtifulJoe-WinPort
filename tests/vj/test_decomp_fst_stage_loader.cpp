#include "decompiled/vj_decomp_fst_stage_loader.hpp"

#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

int g_assertions_passed = 0;

void require_true(bool cond, const char* expr, int line) {
    if (!cond) {
        std::fprintf(stderr, "[FAIL] line %d: %s\n", line, expr);
        std::exit(1);
    }
    ++g_assertions_passed;
}

#define VJ_REQUIRE(expr) require_true((expr), #expr, __LINE__)

void populate_vfs_for_manifest(
    vj::runtime::VjDvdFstVfs& vfs,
    const vj::decompiled::FstEpisodePreloadManifest& manifest,
    uint8_t scene_index
) {
    for (const auto& asset : manifest.shared_assets) {
        (void)vfs.add_memory_override(asset.fst_path, std::vector<uint8_t>(64u, uint8_t{0x5Au}), 10);
    }
    if (scene_index < manifest.scenes.size()) {
        const auto& sc = manifest.scenes[scene_index];
        (void)vfs.add_memory_override(sc.stage_dat_path, std::vector<uint8_t>(128u, uint8_t{0x33u}), 10);
        (void)vfs.add_memory_override(sc.message_eff_path, std::vector<uint8_t>(32u, uint8_t{0x44u}), 10);
    }
}

void test_all_seven_episode_manifests() {
    using namespace vj::decompiled;

    VjDecompFstStageLoader loader;
    VJ_REQUIRE(VjDecompFstStageLoader::total_campaign_scene_count() == 28u);

    uint32_t counted_scenes = 0u;
    for (uint8_t ep_num = 1u; ep_num <= kTotalEpisodes; ++ep_num) {
        const auto ep = static_cast<EpisodeId>(ep_num);
        VJ_REQUIRE(VjDecompFstStageLoader::is_valid_episode(ep));
        const FstEpisodePreloadManifest m = loader.build_episode_manifest(ep, true);
        VJ_REQUIRE(m.episode_number == ep_num);
        VJ_REQUIRE(!m.slug.empty());
        VJ_REQUIRE(!m.shared_assets.empty());
        VJ_REQUIRE(!m.scenes.empty());
        VJ_REQUIRE(m.total_expected_bytes > 0ull);
        counted_scenes += static_cast<uint32_t>(m.scenes.size());
    }
    VJ_REQUIRE(counted_scenes == 28u);

    // Check Episode 1 and Episode 7 movie streams
    const auto ep1 = loader.build_episode_manifest(EpisodeId::Episode1_TheaterAndCity, true);
    const auto ep1_no_mov = loader.build_episode_manifest(EpisodeId::Episode1_TheaterAndCity, false);
    VJ_REQUIRE(ep1.shared_assets.size() == ep1_no_mov.shared_assets.size() + 1u);

    const auto ep7 = loader.build_episode_manifest(EpisodeId::Episode7_FinalBattle, true);
    const auto ep7_no_mov = loader.build_episode_manifest(EpisodeId::Episode7_FinalBattle, false);
    VJ_REQUIRE(ep7.shared_assets.size() == ep7_no_mov.shared_assets.size() + 2u);
}

void test_missing_scene_and_invalid_episode_guards() {
    using namespace vj::decompiled;

    VjDecompFstStageLoader loader;
    vj::runtime::VjDvdFstVfs vfs;

    const auto invalid_ep = static_cast<EpisodeId>(99u);
    VJ_REQUIRE(!VjDecompFstStageLoader::is_valid_episode(invalid_ep));
    VJ_REQUIRE(loader.build_episode_manifest(invalid_ep).scenes.empty());
    VJ_REQUIRE(!loader.find_scene_plan(invalid_ep, 0u).has_value());

    // Episode 2 has 3 scenes (0..2), so index 3 must be rejected cleanly.
    VJ_REQUIRE(loader.find_scene_plan(EpisodeId::Episode2_RedHot, 2u).has_value());
    VJ_REQUIRE(!loader.find_scene_plan(EpisodeId::Episode2_RedHot, 3u).has_value());

    const FstPrefetchPlan bad_plan = loader.plan_scene_prefetch(vfs, EpisodeId::Episode2_RedHot, 9u, false);
    VJ_REQUIRE(!bad_plan.scene_valid);
    VJ_REQUIRE(!bad_plan.all_required_resolved);
    VJ_REQUIRE(bad_plan.items.empty());

    const auto dispatch_bad = loader.enqueue_prefetch_plan(vfs, bad_plan, {});
    VJ_REQUIRE(dispatch_bad.enqueued_count == 0u);

    // Scene code lookup positive + negative
    const auto found_final = loader.find_scene_by_code("st064");
    VJ_REQUIRE(found_final.has_value());
    VJ_REQUIRE(found_final->episode == EpisodeId::Episode7_FinalBattle);
    VJ_REQUIRE(found_final->is_boss_scene);
    VJ_REQUIRE(!loader.find_scene_by_code("st999").has_value());
}

void test_vfs_batch_prefetch_planning_and_dispatch() {
    using namespace vj::decompiled;

    VjDecompFstStageLoader loader;
    vj::runtime::VjDvdFstVfs vfs;

    const auto ep4_manifest = loader.build_episode_manifest(EpisodeId::Episode4_Escape, false);
    // Partially populate VFS (omit /bgm/stage03.sbb) to verify missing required guard.
    populate_vfs_for_manifest(vfs, ep4_manifest, 4u);
    (void)vfs.remove_override("/bgm/stage03.sbb");

    const FstPrefetchPlan partial_plan =
        loader.plan_scene_prefetch(vfs, EpisodeId::Episode4_Escape, 4u, false);
    VJ_REQUIRE(partial_plan.scene_valid);
    VJ_REQUIRE(!partial_plan.all_required_resolved);
    VJ_REQUIRE(partial_plan.missing_required_paths.size() == 1u);
    VJ_REQUIRE(partial_plan.missing_required_paths[0] == "/bgm/stage03.sbb");

    // Restore missing BGM stream and verify full resolution & ascending priority order.
    (void)vfs.add_memory_override("/bgm/stage03.sbb", std::vector<uint8_t>(256u, uint8_t{0x77u}), 10);
    const FstPrefetchPlan full_plan =
        loader.plan_scene_prefetch(vfs, EpisodeId::Episode4_Escape, 4u, false);
    VJ_REQUIRE(full_plan.scene_valid);
    VJ_REQUIRE(full_plan.all_required_resolved);
    VJ_REQUIRE(full_plan.missing_required_paths.empty());
    VJ_REQUIRE(full_plan.items.size() >= 9u);

    // Verify priorities are non-decreasing (0 -> 1 -> 2).
    for (size_t i = 1u; i < full_plan.items.size(); ++i) {
        VJ_REQUIRE(full_plan.items[i - 1u].priority <= full_plan.items[i].priority);
    }

    uint32_t completed_cb_count = 0u;
    const FstPrefetchDispatchSummary dispatch = loader.enqueue_prefetch_plan(
        vfs,
        full_plan,
        [&completed_cb_count](const vj::runtime::DvdReadResult& r) {
            if (r.state == vj::runtime::DvdRequestState::Completed) {
                ++completed_cb_count;
            }
        }
    );
    VJ_REQUIRE(dispatch.enqueued_count == full_plan.items.size());
    VJ_REQUIRE(dispatch.skipped_missing_count == 0u);
    VJ_REQUIRE(dispatch.queued_bytes > 0ull);
    VJ_REQUIRE(vfs.pending_request_count() == dispatch.enqueued_count);

    const uint32_t done = vfs.tick_cycles(1000000ull);
    VJ_REQUIRE(done == dispatch.enqueued_count);
    VJ_REQUIRE(completed_cb_count == dispatch.enqueued_count);
}

} // namespace

int main() {
    test_all_seven_episode_manifests();
    test_missing_scene_and_invalid_episode_guards();
    test_vfs_batch_prefetch_planning_and_dispatch();

    std::printf("[PASS] test_decomp_fst_stage_loader: %d assertions passed.\n", g_assertions_passed);
    return (g_assertions_passed >= 26) ? 0 : 1;
}
