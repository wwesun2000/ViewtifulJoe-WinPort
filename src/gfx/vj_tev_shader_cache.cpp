#include "vj_tev_shader_cache.hpp"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <utility>

namespace vj::gfx {

namespace {

constexpr uint32_t kManifestMagic   = 0x564A5443u; // "VJTC"
constexpr uint32_t kManifestVersion = 1u;

void fnv1a_byte(uint64_t& h, uint8_t b) noexcept {
    h ^= static_cast<uint64_t>(b);
    h *= 1099511628211ull;
}

} // namespace

VjTevShaderCache::VjTevShaderCache(size_t max_entries) noexcept
    : capacity_(max_entries == 0u ? 1u : max_entries) {}

void VjTevShaderCache::reset(size_t max_entries) {
    capacity_         = (max_entries == 0u) ? 1u : max_entries;
    lru_list_.clear();
    index_.clear();
    total_lookups_    = 0ull;
    cache_hits_       = 0ull;
    cache_misses_     = 0ull;
    evictions_        = 0ull;
    prewarmed_loaded_ = 0ull;
}

uint64_t VjTevShaderCache::compute_key_hash(const TevCachePipelineKey& key) noexcept {
    uint64_t h = 14695981039346656037ull; // FNV-1a 64-bit offset basis
    const uint8_t stage_cnt = (key.num_stages > kTevCacheMaxStages) ? kTevCacheMaxStages : key.num_stages;

    fnv1a_byte(h, stage_cnt);
    fnv1a_byte(h, key.vtx_format_mask);
    fnv1a_byte(h, key.alpha_comp_op);
    fnv1a_byte(h, key.blend_mode);
    fnv1a_byte(h, key.fog_mode);

    for (uint8_t i = 0u; i < stage_cnt; ++i) {
        const auto& st = key.stages[i];
        fnv1a_byte(h, st.color_in_a);
        fnv1a_byte(h, st.color_in_b);
        fnv1a_byte(h, st.color_in_c);
        fnv1a_byte(h, st.color_in_d);
        fnv1a_byte(h, st.color_op);
        fnv1a_byte(h, st.alpha_in_a);
        fnv1a_byte(h, st.alpha_in_b);
        fnv1a_byte(h, st.alpha_in_c);
        fnv1a_byte(h, st.alpha_in_d);
        fnv1a_byte(h, st.alpha_op);
        fnv1a_byte(h, st.tex_map);
        fnv1a_byte(h, st.tex_coord);
        fnv1a_byte(h, st.clamp_out ? 1u : 0u);
    }
    return h;
}

std::string VjTevShaderCache::synthesize_hlsl_stub(const TevCachePipelineKey& key, uint64_t hash) {
    char header[160]{};
    std::snprintf(
        header,
        sizeof(header),
        "// VJ TEV Pipeline 0x%016llX (stages=%u, fog=%u)\nfloat4 ps_tev_eval(float4 vtx_col) {\n  float4 prev_reg = vtx_col;\n",
        static_cast<unsigned long long>(hash),
        static_cast<unsigned>(key.num_stages),
        static_cast<unsigned>(key.fog_mode)
    );
    std::string code(header);
    const uint8_t stage_cnt = (key.num_stages > kTevCacheMaxStages) ? kTevCacheMaxStages : key.num_stages;
    for (uint8_t i = 0u; i < stage_cnt; ++i) {
        char line[96]{};
        std::snprintf(
            line,
            sizeof(line),
            "  prev_reg = saturate(prev_reg); // stage %u op=%u\n",
            static_cast<unsigned>(i),
            static_cast<unsigned>(key.stages[i].color_op)
        );
        code += line;
    }
    code += "  return prev_reg;\n}\n";
    return code;
}

void VjTevShaderCache::insert_mru(TevCacheEntry entry) {
    const uint64_t hash = entry.key_hash;
    auto it = index_.find(hash);
    if (it != index_.end()) {
        lru_list_.splice(lru_list_.begin(), lru_list_, it->second);
        *(it->second) = std::move(entry);
        return;
    }

    if (lru_list_.size() >= capacity_) {
        const uint64_t victim_hash = lru_list_.back().key_hash;
        index_.erase(victim_hash);
        lru_list_.pop_back();
        ++evictions_;
    }

    lru_list_.push_front(std::move(entry));
    index_[hash] = lru_list_.begin();
}

const TevCacheEntry& VjTevShaderCache::get_or_compile(
    const TevCachePipelineKey& key,
    bool* out_was_hit
) {
    ++total_lookups_;
    const uint64_t hash = compute_key_hash(key);
    auto it = index_.find(hash);
    if (it != index_.end()) {
        ++cache_hits_;
        ++(it->second->hit_count);
        lru_list_.splice(lru_list_.begin(), lru_list_, it->second);
        if (out_was_hit != nullptr) {
            *out_was_hit = true;
        }
        return *(it->second);
    }

    ++cache_misses_;
    TevCacheEntry compiled{};
    compiled.key_hash    = hash;
    compiled.key         = key;
    compiled.hlsl_source = synthesize_hlsl_stub(key, hash);
    compiled.hit_count   = 1ull;
    compiled.prewarmed   = false;
    insert_mru(std::move(compiled));

    if (out_was_hit != nullptr) {
        *out_was_hit = false;
    }
    return lru_list_.front();
}

bool VjTevShaderCache::contains_hash(uint64_t key_hash) const noexcept {
    return index_.find(key_hash) != index_.end();
}

bool VjTevShaderCache::save_manifest(const std::filesystem::path& manifest_path) const {
    if (manifest_path.empty()) {
        return false;
    }
    std::ofstream ofs(manifest_path, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) {
        return false;
    }

    const uint32_t magic   = kManifestMagic;
    const uint32_t version = kManifestVersion;
    const uint32_t count   = static_cast<uint32_t>(lru_list_.size());
    ofs.write(reinterpret_cast<const char*>(&magic), sizeof(magic));
    ofs.write(reinterpret_cast<const char*>(&version), sizeof(version));
    ofs.write(reinterpret_cast<const char*>(&count), sizeof(count));

    // Write from LRU -> MRU so re-inserting in order restores exact MRU priority
    for (auto rit = lru_list_.rbegin(); rit != lru_list_.rend(); ++rit) {
        ofs.write(reinterpret_cast<const char*>(&rit->key), sizeof(TevCachePipelineKey));
    }

    ofs.flush();
    const bool ok = ofs.good();
    ofs.close();
    return ok;
}

size_t VjTevShaderCache::prewarm_from_manifest(const std::filesystem::path& manifest_path) {
    if (manifest_path.empty()) {
        return 0u;
    }
    std::ifstream ifs(manifest_path, std::ios::binary);
    if (!ifs.is_open()) {
        return 0u;
    }

    uint32_t magic   = 0u;
    uint32_t version = 0u;
    uint32_t count   = 0u;
    ifs.read(reinterpret_cast<char*>(&magic), sizeof(magic));
    ifs.read(reinterpret_cast<char*>(&version), sizeof(version));
    ifs.read(reinterpret_cast<char*>(&count), sizeof(count));

    if (!ifs.good() || magic != kManifestMagic || version != kManifestVersion) {
        ifs.close();
        return 0u;
    }

    size_t loaded = 0u;
    for (uint32_t i = 0u; i < count; ++i) {
        TevCachePipelineKey key{};
        ifs.read(reinterpret_cast<char*>(&key), sizeof(TevCachePipelineKey));
        if (!ifs.good()) {
            break;
        }
        const uint64_t hash = compute_key_hash(key);
        TevCacheEntry entry{};
        entry.key_hash    = hash;
        entry.key         = key;
        entry.hlsl_source = synthesize_hlsl_stub(key, hash);
        entry.hit_count   = 0ull;
        entry.prewarmed   = true;
        insert_mru(std::move(entry));
        ++loaded;
        ++prewarmed_loaded_;
    }

    ifs.close();
    return loaded;
}

VjTevShaderCacheStats VjTevShaderCache::stats() const noexcept {
    VjTevShaderCacheStats st{};
    st.capacity         = capacity_;
    st.current_entries  = lru_list_.size();
    st.total_lookups    = total_lookups_;
    st.cache_hits       = cache_hits_;
    st.cache_misses     = cache_misses_;
    st.evictions        = evictions_;
    st.prewarmed_loaded = prewarmed_loaded_;
    st.hit_ratio        = (total_lookups_ > 0ull)
                              ? (static_cast<double>(cache_hits_) / static_cast<double>(total_lookups_))
                              : 0.0;
    return st;
}

std::vector<uint64_t> VjTevShaderCache::lru_order_mru_to_lru() const {
    std::vector<uint64_t> out;
    out.reserve(lru_list_.size());
    for (const auto& e : lru_list_) {
        out.push_back(e.key_hash);
    }
    return out;
}

} // namespace vj::gfx
