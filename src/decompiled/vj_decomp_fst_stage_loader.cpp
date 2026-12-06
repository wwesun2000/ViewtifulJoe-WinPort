#include "vj_decomp_fst_stage_loader.hpp"

#include <algorithm>
#include <array>

namespace vj::decompiled {

namespace {

// Verified GVFJ08 core player assets (/pld/*) from re_data/fst_manifest.json
constexpr std::array<FstStageAssetRef, 3u> kCoreJoePlayerAssets = {{
    {"/pld/PL00.bin", FstStageAssetKind::PlayerAsset, 0, 141184u, true},
    {"/pld/pl00.mt2", FstStageAssetKind::PlayerAsset, 0, 523968u, true},
    {"/pld/pl00.tpl", FstStageAssetKind::PlayerAsset, 0, 367360u, true}
}};

void append_player_assets(std::vector<FstStageAssetRef>& out) {
    for (const FstStageAssetRef& ref : kCoreJoePlayerAssets) {
        out.push_back(ref);
    }
}

void populate_episode_data(
    EpisodeId episode,
    bool include_movies,
    FstEpisodePreloadManifest& out
) {
    out.episode = episode;
    out.episode_number = static_cast<uint8_t>(episode);

    switch (episode) {
        case EpisodeId::Episode1_TheaterAndCity:
            out.slug = "episode_1_theater_and_city";
            append_player_assets(out.shared_assets);
            out.shared_assets.push_back({"/bgm/stage00.bkr", FstStageAssetKind::BgmBank, 1, 1664u, true});
            out.shared_assets.push_back({"/bgm/stage00.sbb", FstStageAssetKind::BgmStream, 2, 24657920u, true});
            out.shared_assets.push_back({"/se/st00.blk", FstStageAssetKind::SoundBank, 1, 6176u, true});
            out.shared_assets.push_back({"/se/st00.pcm", FstStageAssetKind::SoundPcm, 1, 911295u, true});
            out.shared_assets.push_back({"/voice/ST00_XA.bkr", FstStageAssetKind::VoiceBank, 2, 8032u, false});
            if (include_movies) {
                out.shared_assets.push_back({"/movie/title.h4m", FstStageAssetKind::MovieStream, 3, 54325693u, false});
            }
            out.scenes = {
                {episode, 0u, "st000", "/data/st000.dat", "/core/st000mes.eff", 12901184u, 230048u, false},
                {episode, 1u, "st001", "/data/st001.dat", "/core/st001mes.eff",  9351168u, 809504u, false},
                {episode, 2u, "st002", "/data/st002.dat", "/core/st002mes.eff",  7009760u, 572320u, false},
                {episode, 3u, "st004", "/data/st004.dat", "/core/st004mes.eff",  9832224u, 546848u, true}
            };
            break;

        case EpisodeId::Episode2_RedHot:
            out.slug = "episode_2_red_hot";
            append_player_assets(out.shared_assets);
            out.shared_assets.push_back({"/bgm/stage01.bkr", FstStageAssetKind::BgmBank, 1, 1952u, true});
            out.shared_assets.push_back({"/bgm/stage01.sbb", FstStageAssetKind::BgmStream, 2, 34701312u, true});
            out.shared_assets.push_back({"/se/st01.blk", FstStageAssetKind::SoundBank, 1, 7904u, true});
            out.shared_assets.push_back({"/se/st01.pcm", FstStageAssetKind::SoundPcm, 1, 1107254u, true});
            out.shared_assets.push_back({"/voice/st01_xa.bkr", FstStageAssetKind::VoiceBank, 2, 4480u, false});
            out.scenes = {
                {episode, 0u, "st010", "/data/st010.dat", "/core/st010mes.eff", 13832480u, 746592u, false},
                {episode, 1u, "st011", "/data/st011.dat", "/core/st011mes.eff", 13017440u,   9504u, false},
                {episode, 2u, "st012", "/data/st012.dat", "/core/st012mes.eff",  9218624u, 610016u, true}
            };
            break;

        case EpisodeId::Episode3_Undersea:
            out.slug = "episode_3_undersea";
            append_player_assets(out.shared_assets);
            out.shared_assets.push_back({"/bgm/stage02.bkr", FstStageAssetKind::BgmBank, 1, 1504u, true});
            out.shared_assets.push_back({"/bgm/stage02.sbb", FstStageAssetKind::BgmStream, 2, 27983872u, true});
            out.shared_assets.push_back({"/se/st02.blk", FstStageAssetKind::SoundBank, 1, 7136u, true});
            out.shared_assets.push_back({"/se/st02.pcm", FstStageAssetKind::SoundPcm, 1, 1109819u, true});
            out.shared_assets.push_back({"/voice/st02_xa.bkr", FstStageAssetKind::VoiceBank, 2, 4192u, false});
            out.scenes = {
                {episode, 0u, "st020", "/data/st020.dat", "/core/st020mes.eff",  9193280u, 428992u, false},
                {episode, 1u, "st021", "/data/st021.dat", "/core/st021mes.eff", 12122592u,  25376u, false},
                {episode, 2u, "st022", "/data/st022.dat", "/core/st022mes.eff",  7085952u, 439712u, true}
            };
            break;

        case EpisodeId::Episode4_Escape:
            out.slug = "episode_4_escape";
            append_player_assets(out.shared_assets);
            out.shared_assets.push_back({"/bgm/stage03.bkr", FstStageAssetKind::BgmBank, 1, 1664u, true});
            out.shared_assets.push_back({"/bgm/stage03.sbb", FstStageAssetKind::BgmStream, 2, 26198016u, true});
            out.shared_assets.push_back({"/se/st03.blk", FstStageAssetKind::SoundBank, 1, 3776u, true});
            out.shared_assets.push_back({"/se/st03.pcm", FstStageAssetKind::SoundPcm, 1, 608975u, true});
            out.shared_assets.push_back({"/voice/st03_xa.bkr", FstStageAssetKind::VoiceBank, 2, 2240u, false});
            out.scenes = {
                {episode, 0u, "st030", "/data/st030.dat", "/core/st030mes.eff", 12572416u, 201856u, false},
                {episode, 1u, "st031", "/data/st031.dat", "/core/st031mes.eff",  8617952u, 201856u, false},
                {episode, 2u, "st032", "/data/st032.dat", "/core/st032mes.eff", 13238528u, 206656u, false},
                {episode, 3u, "st033", "/data/st033.dat", "/core/st033mes.eff", 12799776u, 201856u, false},
                {episode, 4u, "st034", "/data/st034.dat", "/core/st034mes.eff",  8916544u, 201856u, true}
            };
            break;

        case EpisodeId::Episode5_Thunderboy:
            out.slug = "episode_5_thunderboy";
            append_player_assets(out.shared_assets);
            out.shared_assets.push_back({"/bgm/stage04.bkr", FstStageAssetKind::BgmBank, 1, 2240u, true});
            out.shared_assets.push_back({"/bgm/stage04.sbb", FstStageAssetKind::BgmStream, 2, 32292864u, true});
            out.shared_assets.push_back({"/se/st04.blk", FstStageAssetKind::SoundBank, 1, 3424u, true});
            out.shared_assets.push_back({"/se/st04.pcm", FstStageAssetKind::SoundPcm, 1, 595390u, true});
            out.shared_assets.push_back({"/voice/st04_xa.bkr", FstStageAssetKind::VoiceBank, 2, 3872u, false});
            out.scenes = {
                {episode, 0u, "st040", "/data/st040.dat", "/core/st040mes.eff", 13901280u,   9024u, false},
                {episode, 1u, "st041", "/data/st041.dat", "/core/st041mes.eff", 10844608u, 595968u, false},
                {episode, 2u, "st042", "/data/st042.dat", "/core/st042mes.eff",  7961664u, 545056u, true}
            };
            break;

        case EpisodeId::Episode6_MagnificentFive:
            out.slug = "episode_6_magnificent_five";
            append_player_assets(out.shared_assets);
            out.shared_assets.push_back({"/bgm/stage05.bkr", FstStageAssetKind::BgmBank, 1, 2240u, true});
            out.shared_assets.push_back({"/bgm/stage05.sbb", FstStageAssetKind::BgmStream, 2, 38027264u, true});
            out.shared_assets.push_back({"/se/st05.blk", FstStageAssetKind::SoundBank, 1, 4896u, true});
            out.shared_assets.push_back({"/se/st05.pcm", FstStageAssetKind::SoundPcm, 1, 395712u, true});
            out.shared_assets.push_back({"/voice/st05_xa.bkr", FstStageAssetKind::VoiceBank, 2, 640u, false});
            out.scenes = {
                {episode, 0u, "st051", "/data/st051.dat", "/core/st051mes.eff", 6513632u, 505120u, true},
                {episode, 1u, "st052", "/data/st052.dat", "/core/st052mes.eff", 6380352u, 505120u, true},
                {episode, 2u, "st053", "/data/st053.dat", "/core/st053mes.eff", 5764864u, 505120u, true},
                {episode, 3u, "st054", "/data/st054.dat", "/core/st054mes.eff", 9320864u, 505120u, true},
                {episode, 4u, "st055", "/data/st055.dat", "/core/st055mes.eff", 9160768u, 515840u, true}
            };
            break;

        case EpisodeId::Episode7_FinalBattle:
            out.slug = "episode_7_final_battle";
            append_player_assets(out.shared_assets);
            out.shared_assets.push_back({"/bgm/stage06.bkr", FstStageAssetKind::BgmBank, 1, 2400u, true});
            out.shared_assets.push_back({"/bgm/stage06.sbb", FstStageAssetKind::BgmStream, 2, 46923776u, true});
            out.shared_assets.push_back({"/bgm/stage08.bkr", FstStageAssetKind::BgmBank, 1, 192u, true});
            out.shared_assets.push_back({"/bgm/stage08.sbb", FstStageAssetKind::BgmStream, 2, 1540096u, true});
            out.shared_assets.push_back({"/se/st06.blk", FstStageAssetKind::SoundBank, 1, 4032u, true});
            out.shared_assets.push_back({"/se/st06.pcm", FstStageAssetKind::SoundPcm, 1, 482694u, true});
            out.shared_assets.push_back({"/se/st08.blk", FstStageAssetKind::SoundBank, 1, 3072u, true});
            out.shared_assets.push_back({"/se/st08.pcm", FstStageAssetKind::SoundPcm, 1, 398752u, true});
            out.shared_assets.push_back({"/voice/st06_xa.bkr", FstStageAssetKind::VoiceBank, 2, 768u, false});
            if (include_movies) {
                out.shared_assets.push_back({"/movie/end.h4m", FstStageAssetKind::MovieStream, 3, 47512340u, false});
                out.shared_assets.push_back({"/movie/end2.h4m", FstStageAssetKind::MovieStream, 3, 1433527u, false});
            }
            out.scenes = {
                {episode, 0u, "st060", "/data/st060.dat", "/core/st060mes.eff", 11559040u, 449408u, false},
                {episode, 1u, "st061", "/data/st061.dat", "/core/st061mes.eff",  8180320u, 460160u, false},
                {episode, 2u, "st062", "/data/st062.dat", "/core/st062mes.eff", 10818432u, 487168u, false},
                {episode, 3u, "st063", "/data/st063.dat", "/core/st063mes.eff", 13029504u, 449408u, true},
                {episode, 4u, "st064", "/data/st064.dat", "/core/st064mes.eff",  7800256u, 816320u, true}
            };
            break;

        default:
            out.slug = "";
            out.episode_number = 0u;
            return;
    }

    uint64_t total_bytes = 0ull;
    for (const FstStageAssetRef& a : out.shared_assets) {
        total_bytes += a.expected_size_bytes;
    }
    for (const FstStageScenePlan& s : out.scenes) {
        total_bytes += s.stage_dat_bytes;
        total_bytes += s.message_eff_bytes;
    }
    out.total_expected_bytes = total_bytes;
}

} // namespace

bool VjDecompFstStageLoader::is_valid_episode(EpisodeId episode) noexcept {
    const uint8_t n = static_cast<uint8_t>(episode);
    return (n >= 1u) && (n <= kTotalEpisodes);
}

std::string_view VjDecompFstStageLoader::asset_kind_to_string(FstStageAssetKind kind) noexcept {
    switch (kind) {
        case FstStageAssetKind::StageData:   return "StageData";
        case FstStageAssetKind::MessageBank: return "MessageBank";
        case FstStageAssetKind::PlayerAsset: return "PlayerAsset";
        case FstStageAssetKind::SoundBank:   return "SoundBank";
        case FstStageAssetKind::SoundPcm:    return "SoundPcm";
        case FstStageAssetKind::BgmBank:     return "BgmBank";
        case FstStageAssetKind::BgmStream:   return "BgmStream";
        case FstStageAssetKind::VoiceBank:   return "VoiceBank";
        case FstStageAssetKind::MovieStream: return "MovieStream";
        default:                             return "Unknown";
    }
}

FstEpisodePreloadManifest VjDecompFstStageLoader::build_episode_manifest(
    EpisodeId episode,
    bool include_movies
) const {
    FstEpisodePreloadManifest manifest{};
    if (!is_valid_episode(episode)) {
        manifest.episode_number = 0u;
        return manifest;
    }
    populate_episode_data(episode, include_movies, manifest);
    return manifest;
}

std::optional<FstStageScenePlan> VjDecompFstStageLoader::find_scene_plan(
    EpisodeId episode,
    uint8_t scene_index
) const {
    if (!is_valid_episode(episode)) {
        return std::nullopt;
    }
    const FstEpisodePreloadManifest manifest = build_episode_manifest(episode, false);
    if (scene_index >= manifest.scenes.size()) {
        return std::nullopt;
    }
    return manifest.scenes[scene_index];
}

std::optional<FstStageScenePlan> VjDecompFstStageLoader::find_scene_by_code(
    std::string_view scene_code
) const {
    if (scene_code.empty()) {
        return std::nullopt;
    }
    for (uint8_t ep = 1u; ep <= kTotalEpisodes; ++ep) {
        const FstEpisodePreloadManifest manifest =
            build_episode_manifest(static_cast<EpisodeId>(ep), false);
        for (const FstStageScenePlan& scene : manifest.scenes) {
            if (scene.scene_code == scene_code) {
                return scene;
            }
        }
    }
    return std::nullopt;
}

FstPrefetchPlan VjDecompFstStageLoader::plan_scene_prefetch(
    const vj::runtime::VjDvdFstVfs& vfs,
    EpisodeId episode,
    uint8_t scene_index,
    bool include_movies
) const {
    FstPrefetchPlan plan{};
    plan.episode = episode;
    plan.scene_index = scene_index;
    plan.scene_valid = false;
    plan.all_required_resolved = false;

    if (!is_valid_episode(episode)) {
        return plan;
    }

    const FstEpisodePreloadManifest manifest = build_episode_manifest(episode, include_movies);
    if (scene_index >= manifest.scenes.size()) {
        return plan;
    }

    plan.scene_valid = true;
    const FstStageScenePlan& scene = manifest.scenes[scene_index];

    std::vector<FstStageAssetRef> combined{};
    combined.reserve(manifest.shared_assets.size() + 2u);
    combined.push_back(FstStageAssetRef{
        scene.stage_dat_path, FstStageAssetKind::StageData, 0, scene.stage_dat_bytes, true
    });
    combined.push_back(FstStageAssetRef{
        scene.message_eff_path, FstStageAssetKind::MessageBank, 0, scene.message_eff_bytes, true
    });
    for (const FstStageAssetRef& shared : manifest.shared_assets) {
        combined.push_back(shared);
    }

    std::stable_sort(combined.begin(), combined.end(),
                     [](const FstStageAssetRef& a, const FstStageAssetRef& b) {
                         return a.prefetch_priority < b.prefetch_priority;
                     });

    bool all_req_ok = true;
    for (const FstStageAssetRef& ref : combined) {
        const vj::runtime::VfsResolvedEntry resolved = vfs.resolve_path(ref.fst_path);
        FstPrefetchPlanItem item{};
        item.fst_path = std::string(ref.fst_path);
        item.kind = ref.kind;
        item.entrynum = resolved.found ? resolved.entrynum : -1;
        item.priority = ref.prefetch_priority;
        item.size_bytes = (resolved.found && resolved.size_bytes > 0u)
            ? resolved.size_bytes
            : ref.expected_size_bytes;
        item.resolved_in_vfs = resolved.found && !resolved.is_dir;
        item.overridden_in_vfs = resolved.is_overridden;
        item.required = ref.required;

        if (!item.resolved_in_vfs && item.required) {
            all_req_ok = false;
            plan.missing_required_paths.push_back(item.fst_path);
        }
        plan.total_planned_bytes += item.size_bytes;
        plan.items.push_back(std::move(item));
    }

    plan.all_required_resolved = all_req_ok;
    return plan;
}

FstPrefetchDispatchSummary VjDecompFstStageLoader::enqueue_prefetch_plan(
    vj::runtime::VjDvdFstVfs& vfs,
    const FstPrefetchPlan& plan,
    vj::runtime::DvdReadCallback callback
) const {
    FstPrefetchDispatchSummary summary{};
    if (!plan.scene_valid) {
        return summary;
    }

    for (const FstPrefetchPlanItem& item : plan.items) {
        if (!item.resolved_in_vfs) {
            ++summary.skipped_missing_count;
            continue;
        }
        const uint64_t req_id = vfs.enqueue_read_path(
            item.fst_path,
            0u,
            item.size_bytes,
            item.priority,
            callback
        );
        if (req_id != 0ull) {
            ++summary.enqueued_count;
            summary.queued_bytes += item.size_bytes;
            summary.request_ids.push_back(req_id);
        } else {
            ++summary.skipped_missing_count;
        }
    }
    return summary;
}

uint32_t VjDecompFstStageLoader::total_campaign_scene_count() noexcept {
    // Ep1(4) + Ep2(3) + Ep3(3) + Ep4(5) + Ep5(3) + Ep6(5) + Ep7(5) = 28 scenes
    return 28u;
}

} // namespace vj::decompiled
