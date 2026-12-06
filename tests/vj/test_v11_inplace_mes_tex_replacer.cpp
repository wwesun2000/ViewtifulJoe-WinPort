#include "../../src/l10n/vj_v11_inplace_mes_tex_replacer.hpp"

#include <cassert>
#include <cstdint>
#include <iostream>
#include <vector>

namespace {

void test_strict_miss_no_hex_fallback_and_lru_eviction() {
    vj::VjV11InplaceMesTexReplacer rep(2u, 65536u, 4u);

    // Reject hex-key fallback specs
    assert(!rep.register_spec({0x1111ull, "0x0000000000001111"}));
    assert(!rep.register_spec({0x1111ull, "sprite:0x0000000000001111"}));
    assert(!rep.register_spec({0x1111ull, ""}));

    // Register 3 valid localized specs
    assert(rep.register_spec({0xAAAAull, "PRESS START"}));
    assert(rep.register_spec({0xBBBBull, "NEW GAME"}));
    assert(rep.register_spec({0xCCCCull, "CONTINUE"}));

    // Unmapped hash strictly returns false and logs candidate
    std::vector<uint8_t> rgba;
    assert(!rep.try_replace_texture(0xDEADull, 64u, 16u, 8u, rgba));
    assert(!rep.try_replace_texture(0xDEADull, 64u, 16u, 8u, rgba));
    const auto cands = rep.snapshot_unmapped_candidates();
    assert(cands.size() == 1u && cands[0].content_hash == 0xDEADull && cands[0].seen_count == 2u);

    // Mapped hash renders exact RGBA8 buffer with transparent corner (alpha == 0)
    assert(rep.try_replace_texture(0xAAAAull, 32u, 16u, 8u, rgba));
    assert(rgba.size() == 32u * 16u * 4u);
    assert(rgba[3u] == 0u); // transparent background, no dark plaque

    // Cache hit
    assert(rep.try_replace_texture(0xAAAAull, 32u, 16u, 8u, rgba));
    assert(rep.telemetry().cache_hits == 1u);

    // Insert 2 more -> triggers LRU eviction (max_entries = 2)
    assert(rep.try_replace_texture(0xBBBBull, 32u, 16u, 8u, rgba));
    assert(rep.try_replace_texture(0xCCCCull, 32u, 16u, 8u, rgba));
    const auto t = rep.telemetry();
    assert(t.current_entries == 2u);
    assert(t.lru_evictions == 1u);
}

} // namespace

int main() {
    test_strict_miss_no_hex_fallback_and_lru_eviction();
    std::cout << "[PASS] test_v11_inplace_mes_tex_replacer (all suites passed)\n";
    return 0;
}
