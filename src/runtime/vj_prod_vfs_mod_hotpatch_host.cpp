#include "vj_prod_vfs_mod_hotpatch_host.hpp"

#include <algorithm>
#include <bit>
#include <cstring>

namespace vj::runtime {

namespace {

struct EpisodeStaticAsset {
    const char*        fst_path;
    ProdStageAssetKind kind;
    int32_t            priority;
    uint32_t           expected_bytes;
};

struct EpisodeStaticDescriptor {
    uint8_t                   episode_number;
    const char*               slug;
    const EpisodeStaticAsset* assets;
    std::size_t               asset_count;
};

// Authentic GVFJ08 FST entries verbatim from re_data/fst_manifest.json (312 file entries).
constexpr EpisodeStaticAsset kEp1Assets[] = {
    {"/data/st000.dat",    ProdStageAssetKind::StageData,   1, 12901184u},
    {"/data/st001.dat",    ProdStageAssetKind::StageData,   2,  9351168u},
    {"/data/st002.dat",    ProdStageAssetKind::StageData,   2,  7009760u},
    {"/data/st004.dat",    ProdStageAssetKind::StageData,   2,  9832224u},
    {"/core/st000mes.eff", ProdStageAssetKind::MessageBank, 1,   230048u},
    {"/core/st001mes.eff", ProdStageAssetKind::MessageBank, 2,   809504u},
    {"/se/st00.blk",       ProdStageAssetKind::SoundBank,   1,     6176u},
    {"/bgm/stage00.bkr",   ProdStageAssetKind::BgmBank,     1,     1664u},
    {"/bgm/stage00.sbb",   ProdStageAssetKind::BgmStream,   4, 24657920u},
};

constexpr EpisodeStaticAsset kEp2Assets[] = {
    {"/data/st010.dat",    ProdStageAssetKind::StageData,   1, 13832480u},
    {"/data/st011.dat",    ProdStageAssetKind::StageData,   2, 13017440u},
    {"/data/st012.dat",    ProdStageAssetKind::StageData,   2,  9218624u},
    {"/core/st010mes.eff", ProdStageAssetKind::MessageBank, 1,   746592u},
    {"/core/st012mes.eff", ProdStageAssetKind::MessageBank, 2,   610016u},
    {"/se/st01.blk",       ProdStageAssetKind::SoundBank,   1,     7904u},
    {"/bgm/stage01.bkr",   ProdStageAssetKind::BgmBank,     1,     1952u},
    {"/bgm/stage01.sbb",   ProdStageAssetKind::BgmStream,   4, 34701312u},
};

constexpr EpisodeStaticAsset kEp3Assets[] = {
    {"/data/st020.dat",    ProdStageAssetKind::StageData,   1,  9193280u},
    {"/data/st021.dat",    ProdStageAssetKind::StageData,   2, 12122592u},
    {"/data/st022.dat",    ProdStageAssetKind::StageData,   2,  7085952u},
    {"/core/st020mes.eff", ProdStageAssetKind::MessageBank, 1,   428992u},
    {"/core/st022mes.eff", ProdStageAssetKind::MessageBank, 2,   439712u},
    {"/se/st02.blk",       ProdStageAssetKind::SoundBank,   1,     7136u},
    {"/bgm/stage02.bkr",   ProdStageAssetKind::BgmBank,     1,     1504u},
    {"/bgm/stage02.sbb",   ProdStageAssetKind::BgmStream,   4, 27983872u},
};

constexpr EpisodeStaticAsset kEp4Assets[] = {
    {"/data/st030.dat",    ProdStageAssetKind::StageData,   1, 12572416u},
    {"/data/st031.dat",    ProdStageAssetKind::StageData,   2,  8617952u},
    {"/data/st032.dat",    ProdStageAssetKind::StageData,   2, 13238528u},
    {"/data/st033.dat",    ProdStageAssetKind::StageData,   2, 12799776u},
    {"/data/st034.dat",    ProdStageAssetKind::StageData,   2,  8916544u},
    {"/core/st030mes.eff", ProdStageAssetKind::MessageBank, 1,   201856u},
    {"/bgm/stage03.bkr",   ProdStageAssetKind::BgmBank,     1,     1664u},
    {"/bgm/stage03.sbb",   ProdStageAssetKind::BgmStream,   4, 26198016u},
};

constexpr EpisodeStaticAsset kEp5Assets[] = {
    {"/data/st040.dat",    ProdStageAssetKind::StageData,   1, 13901280u},
    {"/data/st041.dat",    ProdStageAssetKind::StageData,   2, 10844608u},
    {"/data/st042.dat",    ProdStageAssetKind::StageData,   2,  7961664u},
    {"/core/st041mes.eff", ProdStageAssetKind::MessageBank, 1,   595968u},
    {"/core/st042mes.eff", ProdStageAssetKind::MessageBank, 2,   545056u},
    {"/se/st04.blk",       ProdStageAssetKind::SoundBank,   1,     3424u},
    {"/bgm/stage04.bkr",   ProdStageAssetKind::BgmBank,     1,     2240u},
    {"/bgm/stage04.sbb",   ProdStageAssetKind::BgmStream,   4, 32292864u},
};

constexpr EpisodeStaticAsset kEp6Assets[] = {
    {"/data/st051.dat",    ProdStageAssetKind::StageData,   1,  6513632u},
    {"/data/st052.dat",    ProdStageAssetKind::StageData,   2,  6380352u},
    {"/data/st053.dat",    ProdStageAssetKind::StageData,   2,  5764864u},
    {"/data/st054.dat",    ProdStageAssetKind::StageData,   2,  9320864u},
    {"/data/st055.dat",    ProdStageAssetKind::StageData,   2,  9160768u},
    {"/core/st051mes.eff", ProdStageAssetKind::MessageBank, 1,   505120u},
    {"/bgm/stage05.bkr",   ProdStageAssetKind::BgmBank,     1,     2240u},
    {"/bgm/stage05.sbb",   ProdStageAssetKind::BgmStream,   4, 38027264u},
};

constexpr EpisodeStaticAsset kEp7Assets[] = {
    {"/data/st060.dat",    ProdStageAssetKind::StageData,   1, 11559040u},
    {"/data/st061.dat",    ProdStageAssetKind::StageData,   2,  8180320u},
    {"/data/st062.dat",    ProdStageAssetKind::StageData,   2, 10818432u},
    {"/data/st063.dat",    ProdStageAssetKind::StageData,   2, 13029504u},
    {"/core/st060mes.eff", ProdStageAssetKind::MessageBank, 1,   449408u},
    {"/core/st064mes.eff", ProdStageAssetKind::MessageBank, 2,   816320u},
    {"/bgm/stage06.bkr",   ProdStageAssetKind::BgmBank,     1,     2400u},
    {"/bgm/stage06.sbb",   ProdStageAssetKind::BgmStream,   4, 46923776u},
};

constexpr EpisodeStaticDescriptor kEpisodes[] = {
    {1u, "ep1_joe_in_the_city",        kEp1Assets, sizeof(kEp1Assets) / sizeof(kEp1Assets[0])},
    {2u, "ep2_some_like_it_red_hot",   kEp2Assets, sizeof(kEp2Assets) / sizeof(kEp2Assets[0])},
    {3u, "ep3_2000000_leagues",        kEp3Assets, sizeof(kEp3Assets) / sizeof(kEp3Assets[0])},
    {4u, "ep4_viewtiful_escape",       kEp4Assets, sizeof(kEp4Assets) / sizeof(kEp4Assets[0])},
    {5u, "ep5_midnight_thunderboy",    kEp5Assets, sizeof(kEp5Assets) / sizeof(kEp5Assets[0])},
    {6u, "ep6_the_magnificent_five",   kEp6Assets, sizeof(kEp6Assets) / sizeof(kEp6Assets[0])},
    {7u, "ep7_the_show_must_go_on",    kEp7Assets, sizeof(kEp7Assets) / sizeof(kEp7Assets[0])},
};

} // namespace

VjProdVfsModHotpatchHost::VjProdVfsModHotpatchHost(ProdVfsModHostConfig cfg)
    : cfg_(std::move(cfg)) {
    reset();
}

void VjProdVfsModHotpatchHost::reset() {
    base_fst_.clear();
    mod_overrides_.clear();
    allowed_regions_.clear();
    applied_patches_.clear();
    total_lookups_   = 0ull;
    rejected_unsafe_ = 0ull;
    override_hits_   = 0ull;
    base_fst_hits_   = 0ull;
    failed_lookups_  = 0ull;

    if (cfg_.enable_default_mem1_patch_region) {
        (void)allow_hotpatch_region(kProdGvfj08PatchBase, kProdGvfj08PatchSize, "gvfj08_data_rodata_bss");
    }
}

bool VjProdVfsModHotpatchHost::validate_and_normalize_vpath(
    std::string_view raw_path,
    std::string& out_canonical
) {
    out_canonical.clear();
    if (raw_path.empty()) {
        return false;
    }

    for (const char ch : raw_path) {
        const unsigned char uc = static_cast<unsigned char>(ch);
        if (uc < 0x20u || ch == '\\' || ch == ':' || ch == '\0') {
            return false;
        }
    }

    // Split by '/' and reject "." or ".." path traversal segments.
    std::vector<std::string_view> parts{};
    std::size_t pos = 0u;
    while (pos < raw_path.size()) {
        while (pos < raw_path.size() && raw_path[pos] == '/') {
            ++pos;
        }
        if (pos >= raw_path.size()) {
            break;
        }
        std::size_t end = pos;
        while (end < raw_path.size() && raw_path[end] != '/') {
            ++end;
        }
        const std::string_view seg = raw_path.substr(pos, end - pos);
        if (seg == "." || seg == "..") {
            return false;
        }
        parts.push_back(seg);
        pos = end;
    }

    if (parts.empty()) {
        return false;
    }

    for (const std::string_view seg : parts) {
        out_canonical.push_back('/');
        out_canonical.append(seg);
    }
    return true;
}

bool VjProdVfsModHotpatchHost::register_base_fst_file(
    std::string_view virtual_path,
    std::vector<uint8_t> payload
) {
    std::string canonical{};
    if (!validate_and_normalize_vpath(virtual_path, canonical)) {
        return false;
    }
    base_fst_[canonical] = std::move(payload);
    return true;
}

bool VjProdVfsModHotpatchHost::register_mod_override(
    std::string_view mod_id,
    std::string_view game_id_filter,
    std::string_view virtual_path,
    std::vector<uint8_t> payload,
    int32_t priority
) {
    if (mod_id.empty()) {
        return false;
    }
    if (!game_id_filter.empty() && game_id_filter != "*" && game_id_filter != cfg_.active_game_id) {
        return false;
    }
    std::string canonical{};
    if (!validate_and_normalize_vpath(virtual_path, canonical)) {
        return false;
    }

    auto& list = mod_overrides_[canonical];
    // Replace if same mod_id already exists on this path; otherwise append.
    bool replaced = false;
    for (auto& entry : list) {
        if (entry.mod_id == mod_id) {
            entry.priority = priority;
            entry.payload  = std::move(payload);
            replaced = true;
            break;
        }
    }
    if (!replaced) {
        ModOverrideEntry entry{};
        entry.mod_id   = std::string(mod_id);
        entry.priority = priority;
        entry.payload  = std::move(payload);
        list.push_back(std::move(entry));
    }

    // Keep descending priority order (stable for equal priorities).
    std::stable_sort(
        list.begin(),
        list.end(),
        [](const ModOverrideEntry& a, const ModOverrideEntry& b) {
            return a.priority > b.priority;
        }
    );
    return true;
}

ProdVfsLookupResult VjProdVfsModHotpatchHost::resolve_path(std::string_view virtual_path) {
    ++total_lookups_;
    ProdVfsLookupResult res{};
    std::string canonical{};
    if (!validate_and_normalize_vpath(virtual_path, canonical)) {
        ++rejected_unsafe_;
        res.rejected_unsafe = true;
        res.error           = "Unsafe or malformed virtual path";
        return res;
    }
    res.canonical_path = canonical;

    const auto mod_it = mod_overrides_.find(canonical);
    if (mod_it != mod_overrides_.end() && !mod_it->second.empty()) {
        const ModOverrideEntry& top = mod_it->second.front();
        ++override_hits_;
        res.found         = true;
        res.from_override = true;
        res.priority      = top.priority;
        res.size_bytes    = static_cast<uint32_t>(top.payload.size());
        res.mod_id        = top.mod_id;
        return res;
    }

    const auto base_it = base_fst_.find(canonical);
    if (base_it != base_fst_.end()) {
        ++base_fst_hits_;
        res.found         = true;
        res.from_override = false;
        res.priority      = 0;
        res.size_bytes    = static_cast<uint32_t>(base_it->second.size());
        return res;
    }

    ++failed_lookups_;
    res.error = "Path not found in mod overrides or base FST";
    return res;
}

ProdVfsReadResult VjProdVfsModHotpatchHost::read_file(
    std::string_view virtual_path,
    uint32_t offset,
    uint32_t length
) {
    ProdVfsReadResult out{};
    const ProdVfsLookupResult lookup = resolve_path(virtual_path);
    out.canonical_path  = lookup.canonical_path;
    out.rejected_unsafe = lookup.rejected_unsafe;
    out.from_override   = lookup.from_override;

    if (!lookup.found) {
        out.error = lookup.error;
        return out;
    }

    const std::vector<uint8_t>* src = nullptr;
    if (lookup.from_override) {
        src = &mod_overrides_.at(lookup.canonical_path).front().payload;
    } else {
        src = &base_fst_.at(lookup.canonical_path);
    }

    if (offset > src->size()) {
        out.error = "Read offset out of bounds";
        return out;
    }
    const std::size_t remaining = src->size() - static_cast<std::size_t>(offset);
    const std::size_t to_read   = (length == 0u)
                                      ? remaining
                                      : (std::min)(remaining, static_cast<std::size_t>(length));
    out.data.assign(
        src->begin() + static_cast<std::ptrdiff_t>(offset),
        src->begin() + static_cast<std::ptrdiff_t>(offset + to_read)
    );
    out.ok = true;
    return out;
}

ProdVfsStats VjProdVfsModHotpatchHost::vfs_stats() const noexcept {
    ProdVfsStats st{};
    st.total_lookups       = total_lookups_;
    st.rejected_unsafe     = rejected_unsafe_;
    st.override_hits       = override_hits_;
    st.base_fst_hits       = base_fst_hits_;
    st.failed_lookups      = failed_lookups_;
    st.base_file_count     = base_fst_.size();
    st.override_file_count = mod_overrides_.size();
    return st;
}

bool VjProdVfsModHotpatchHost::overlaps_protected_text(uint32_t addr, std::size_t len) noexcept {
    if (len == 0u) {
        return false;
    }
    const uint64_t start = static_cast<uint64_t>(addr);
    const uint64_t end   = start + static_cast<uint64_t>(len);
    return (start < static_cast<uint64_t>(kProdGvfj08TextEnd)) &&
           (end > static_cast<uint64_t>(kProdGvfj08TextBase));
}

std::size_t VjProdVfsModHotpatchHost::patch_value_size(ModPatchValueType t) noexcept {
    switch (t) {
        case ModPatchValueType::U8:    return 1u;
        case ModPatchValueType::U16Be: return 2u;
        case ModPatchValueType::U32Be: return 4u;
        case ModPatchValueType::F32Be: return 4u;
    }
    return 0u;
}

bool VjProdVfsModHotpatchHost::allow_hotpatch_region(
    uint32_t base_addr,
    uint32_t byte_size,
    std::string label
) {
    if (byte_size == 0u) {
        return false;
    }
    if (overlaps_protected_text(base_addr, byte_size)) {
        return false;
    }
    ModPatchAllowedRegion reg{};
    reg.base_addr = base_addr;
    reg.byte_size = byte_size;
    reg.label     = std::move(label);
    allowed_regions_.push_back(std::move(reg));
    return true;
}

bool VjProdVfsModHotpatchHost::is_hotpatch_range_allowed(uint32_t addr, std::size_t len) const noexcept {
    if (len == 0u || overlaps_protected_text(addr, len)) {
        return false;
    }
    const uint64_t start = static_cast<uint64_t>(addr);
    const uint64_t end   = start + static_cast<uint64_t>(len);
    for (const auto& reg : allowed_regions_) {
        const uint64_t r_start = static_cast<uint64_t>(reg.base_addr);
        const uint64_t r_end   = r_start + static_cast<uint64_t>(reg.byte_size);
        if (start >= r_start && end <= r_end) {
            return true;
        }
    }
    return false;
}

void VjProdVfsModHotpatchHost::encode_value_be(const ModPatchWriteOp& op, uint8_t out_bytes[4]) noexcept {
    uint32_t bits = op.u32_val;
    if (op.type == ModPatchValueType::F32Be) {
        bits = std::bit_cast<uint32_t>(op.f32_val);
    }
    switch (op.type) {
        case ModPatchValueType::U8:
            out_bytes[0] = static_cast<uint8_t>(bits & 0xFFu);
            break;
        case ModPatchValueType::U16Be:
            out_bytes[0] = static_cast<uint8_t>((bits >> 8u) & 0xFFu);
            out_bytes[1] = static_cast<uint8_t>(bits & 0xFFu);
            break;
        case ModPatchValueType::U32Be:
        case ModPatchValueType::F32Be:
            out_bytes[0] = static_cast<uint8_t>((bits >> 24u) & 0xFFu);
            out_bytes[1] = static_cast<uint8_t>((bits >> 16u) & 0xFFu);
            out_bytes[2] = static_cast<uint8_t>((bits >> 8u) & 0xFFu);
            out_bytes[3] = static_cast<uint8_t>(bits & 0xFFu);
            break;
    }
}

bool VjProdVfsModHotpatchHost::is_hotpatch_applied(const std::string& patch_id) const noexcept {
    for (const auto& rec : applied_patches_) {
        if (rec.patch_id == patch_id) {
            return true;
        }
    }
    return false;
}

ModPatchApplyResult VjProdVfsModHotpatchHost::apply_hotpatch_bundle(
    const ModPatchBundle& bundle,
    const ModPatchReadMemFn& read_mem,
    const ModPatchWriteMemFn& write_mem
) {
    ModPatchApplyResult res{};
    if (bundle.patch_id.empty()) {
        res.status = ModPatchStatus::ParseError;
        return res;
    }
    if (!bundle.game_id.empty() && bundle.game_id != "*" && bundle.game_id != cfg_.active_game_id) {
        res.status = ModPatchStatus::GameIdSkipped;
        return res;
    }
    if (is_hotpatch_applied(bundle.patch_id)) {
        res.status = ModPatchStatus::DuplicatePatchId;
        return res;
    }
    if (!read_mem || !write_mem) {
        res.status = ModPatchStatus::MemoryIoFailed;
        return res;
    }

    // Pre-validate every write against .text block and allowed regions before mutating memory.
    for (const auto& op : bundle.writes) {
        const std::size_t sz = patch_value_size(op.type);
        if (!is_hotpatch_range_allowed(op.addr, sz)) {
            res.status = ModPatchStatus::OutOfBoundsRegion;
            return res;
        }
    }

    ModPatchAppliedRecord record{};
    record.patch_id = bundle.patch_id;

    auto rollback_partial = [&]() {
        for (auto it = record.backups.rbegin(); it != record.backups.rend(); ++it) {
            (void)write_mem(it->addr, it->original_bytes.data(), it->original_bytes.size());
        }
        res.rolled_back_on_error = !record.backups.empty();
        res.writes_applied       = 0u;
    };

    for (const auto& op : bundle.writes) {
        const std::size_t sz = patch_value_size(op.type);
        std::vector<uint8_t> orig(sz, 0u);
        if (!read_mem(op.addr, orig.data(), sz)) {
            rollback_partial();
            res.status = ModPatchStatus::MemoryIoFailed;
            return res;
        }

        if (op.expected_u32.has_value()) {
            uint32_t observed = 0u;
            for (std::size_t i = 0u; i < sz; ++i) {
                observed = (observed << 8u) | static_cast<uint32_t>(orig[i]);
            }
            if (observed != *op.expected_u32) {
                rollback_partial();
                res.status = ModPatchStatus::ExpectedBytesMismatch;
                return res;
            }
        }

        uint8_t encoded[4] = {0u, 0u, 0u, 0u};
        encode_value_be(op, encoded);
        if (!write_mem(op.addr, encoded, sz)) {
            rollback_partial();
            res.status = ModPatchStatus::MemoryIoFailed;
            return res;
        }

        ModPatchBackupSlice slice{};
        slice.addr           = op.addr;
        slice.original_bytes = std::move(orig);
        record.backups.push_back(std::move(slice));
        ++res.writes_applied;
    }

    applied_patches_.push_back(std::move(record));
    res.status = ModPatchStatus::Ok;
    return res;
}

bool VjProdVfsModHotpatchHost::rollback_hotpatch(
    const std::string& patch_id,
    const ModPatchWriteMemFn& write_mem
) {
    if (!write_mem) {
        return false;
    }
    for (auto it = applied_patches_.begin(); it != applied_patches_.end(); ++it) {
        if (it->patch_id == patch_id) {
            for (auto bit = it->backups.rbegin(); bit != it->backups.rend(); ++bit) {
                if (!write_mem(bit->addr, bit->original_bytes.data(), bit->original_bytes.size())) {
                    return false;
                }
            }
            applied_patches_.erase(it);
            return true;
        }
    }
    return false;
}

std::size_t VjProdVfsModHotpatchHost::rollback_all_hotpatches(const ModPatchWriteMemFn& write_mem) {
    if (!write_mem) {
        return 0u;
    }
    std::size_t count = 0u;
    while (!applied_patches_.empty()) {
        const auto rec = std::move(applied_patches_.back());
        applied_patches_.pop_back();
        for (auto bit = rec.backups.rbegin(); bit != rec.backups.rend(); ++bit) {
            (void)write_mem(bit->addr, bit->original_bytes.data(), bit->original_bytes.size());
        }
        ++count;
    }
    return count;
}

ProdEpisodePreloadPlan VjProdVfsModHotpatchHost::plan_episode_preload(
    uint8_t episode_number,
    bool include_bgm_streams
) const {
    ProdEpisodePreloadPlan plan{};
    plan.episode_number = episode_number;
    if (episode_number < kProdEpisodeMin || episode_number > kProdEpisodeMax) {
        plan.valid_episode = false;
        return plan;
    }

    const EpisodeStaticDescriptor& desc = kEpisodes[episode_number - 1u];
    plan.valid_episode = true;
    plan.episode_slug  = desc.slug;

    for (std::size_t i = 0u; i < desc.asset_count; ++i) {
        const EpisodeStaticAsset& a = desc.assets[i];
        if (!include_bgm_streams && a.kind == ProdStageAssetKind::BgmStream) {
            continue;
        }
        ProdPreloadItem item{};
        item.fst_path          = a.fst_path;
        item.kind              = a.kind;
        item.prefetch_priority = a.priority;
        item.expected_bytes    = a.expected_bytes;
        item.effective_bytes   = a.expected_bytes;

        const auto mod_it = mod_overrides_.find(item.fst_path);
        if (mod_it != mod_overrides_.end() && !mod_it->second.empty()) {
            item.resolved_in_vfs   = true;
            item.overridden_in_vfs = true;
            item.effective_bytes   = static_cast<uint32_t>(mod_it->second.front().payload.size());
            ++plan.resolved_count;
            ++plan.overridden_count;
            plan.total_resolved_bytes += static_cast<uint64_t>(item.effective_bytes);
        } else {
            const auto base_it = base_fst_.find(item.fst_path);
            if (base_it != base_fst_.end()) {
                item.resolved_in_vfs   = true;
                item.overridden_in_vfs = false;
                item.effective_bytes   = static_cast<uint32_t>(base_it->second.size());
                ++plan.resolved_count;
                plan.total_resolved_bytes += static_cast<uint64_t>(item.effective_bytes);
            }
        }

        plan.total_expected_bytes += static_cast<uint64_t>(item.expected_bytes);
        plan.items.push_back(std::move(item));
    }

    std::stable_sort(
        plan.items.begin(),
        plan.items.end(),
        [](const ProdPreloadItem& a, const ProdPreloadItem& b) {
            return a.prefetch_priority < b.prefetch_priority;
        }
    );
    return plan;
}

} // namespace vj::runtime
