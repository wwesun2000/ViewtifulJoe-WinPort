#include "vj_tev_shader_cache.hpp"

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <system_error>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check_true(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

vj::gfx::TevCachePipelineKey make_key(uint8_t num_stages, uint8_t blend_mode, uint8_t color_op) {
    vj::gfx::TevCachePipelineKey k{};
    k.num_stages      = num_stages;
    k.vtx_format_mask = 0x07u;
    k.blend_mode      = blend_mode;
    for (uint8_t i = 0u; i < num_stages; ++i) {
        k.stages[i].color_op = color_op;
        k.stages[i].tex_map  = i;
    }
    return k;
}

#define VJ_EXPECT(expr) check_true(static_cast<bool>(expr), #expr, __LINE__)

void test_hash_stability_and_inactive_stage_invariance() {
    auto k1 = make_key(2u, 1u, 0u);
    auto k2 = make_key(2u, 1u, 0u);
    // Modifying inactive stage 5 must NOT change canonical hash when num_stages == 2
    k2.stages[5].color_op = 9u;
    const uint64_t h1 = vj::gfx::VjTevShaderCache::compute_key_hash(k1);
    const uint64_t h2 = vj::gfx::VjTevShaderCache::compute_key_hash(k2);
    VJ_EXPECT(h1 == h2);
    VJ_EXPECT(h1 != 0ull);

    // Changing blend_mode or active stage produces distinct hash
    auto k3 = make_key(2u, 2u, 0u);
    auto k4 = make_key(3u, 1u, 0u);
    VJ_EXPECT(vj::gfx::VjTevShaderCache::compute_key_hash(k3) != h1);
    VJ_EXPECT(vj::gfx::VjTevShaderCache::compute_key_hash(k4) != h1);
    VJ_EXPECT(vj::gfx::VjTevShaderCache::compute_key_hash(k3) != vj::gfx::VjTevShaderCache::compute_key_hash(k4));
}

void test_lru_eviction_order_and_hlsl_safety() {
    vj::gfx::VjTevShaderCache cache(3u);

    const auto kA = make_key(1u, 0u, 1u);
    const auto kB = make_key(2u, 0u, 2u);
    const auto kC = make_key(3u, 0u, 3u);
    const auto kD = make_key(4u, 0u, 4u);

    bool hit = true;
    const auto& eA = cache.get_or_compile(kA, &hit);
    VJ_EXPECT(!hit);
    VJ_EXPECT(eA.hlsl_source.find("ps_tev_eval") != std::string::npos);
    VJ_EXPECT(eA.hlsl_source.find("pass") == std::string::npos);
    VJ_EXPECT(eA.hlsl_source.find("sample") == std::string::npos);

    const uint64_t hA = eA.key_hash;
    const uint64_t hB = cache.get_or_compile(kB, &hit).key_hash;
    VJ_EXPECT(!hit);
    const uint64_t hC = cache.get_or_compile(kC, &hit).key_hash;
    VJ_EXPECT(!hit);

    // Touch A -> MRU order becomes [A, C, B] (B is now LRU victim)
    cache.get_or_compile(kA, &hit);
    VJ_EXPECT(hit);
    const auto order1 = cache.lru_order_mru_to_lru();
    VJ_EXPECT(order1.size() == 3u && order1[0] == hA && order1[1] == hC && order1[2] == hB);

    // Insert D -> evicts B, MRU order becomes [D, A, C]
    const uint64_t hD = cache.get_or_compile(kD, &hit).key_hash;
    VJ_EXPECT(!hit);
    VJ_EXPECT(!cache.contains_hash(hB));
    VJ_EXPECT(cache.contains_hash(hA));
    VJ_EXPECT(cache.contains_hash(hC));
    VJ_EXPECT(cache.contains_hash(hD));
    VJ_EXPECT(cache.stats().evictions == 1ull);
}

void test_manifest_roundtrip_and_prewarm_hit_ratio() {
    vj::gfx::VjTevShaderCache src_cache(16u);
    const auto k1 = make_key(1u, 1u, 1u);
    const auto k2 = make_key(2u, 1u, 2u);
    const auto k3 = make_key(3u, 2u, 3u);
    (void)src_cache.get_or_compile(k1);
    (void)src_cache.get_or_compile(k2);
    (void)src_cache.get_or_compile(k3);

    const auto manifest_path = std::filesystem::temp_directory_path() / "vj_test_tev_cache_manifest.bin";
    VJ_EXPECT(src_cache.save_manifest(manifest_path));

    // Pre-warm a cold cache from disk manifest -> 100% hit ratio on subsequent lookups!
    vj::gfx::VjTevShaderCache warm_cache(16u);
    VJ_EXPECT(warm_cache.prewarm_from_manifest(manifest_path) == 3u);
    VJ_EXPECT(warm_cache.stats().prewarmed_loaded == 3ull);
    VJ_EXPECT(warm_cache.stats().current_entries == 3u);

    bool h1 = false, h2 = false, h3 = false;
    const auto& r1 = warm_cache.get_or_compile(k1, &h1);
    const auto& r2 = warm_cache.get_or_compile(k2, &h2);
    const auto& r3 = warm_cache.get_or_compile(k3, &h3);
    VJ_EXPECT(h1 && h2 && h3);
    VJ_EXPECT(r1.prewarmed && r2.prewarmed && r3.prewarmed);
    VJ_EXPECT(std::fabs(warm_cache.stats().hit_ratio - 1.0) < 1e-6);

    std::error_code ec;
    std::filesystem::remove(manifest_path, ec);
}

} // namespace

int main() {
    test_hash_stability_and_inactive_stage_invariance();
    test_lru_eviction_order_and_hlsl_safety();
    test_manifest_roundtrip_and_prewarm_hit_ratio();

    std::cout << "test_tev_shader_cache: " << g_assertions << " assertions, "
              << g_failures << " failures.\n";
    return (g_failures == 0) ? 0 : 1;
}
