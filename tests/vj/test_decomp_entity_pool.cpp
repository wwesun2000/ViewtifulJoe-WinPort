#include "../../src/decompiled/vj_decomp_entity_pool.hpp"

#include <cstdint>
#include <iostream>
#include <vector>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check((expr), #expr)

} // namespace

int main() {
    using namespace vj::decompiled;

    VjDecompEntityPool pool;
    VJ_CHECK(pool.capacity() == VjDecompEntityPool::kCapacity);
    VJ_CHECK(pool.live_count() == 0u);
    VJ_CHECK(!pool.is_alive(EntPoolHandle{}));

    // 1. Spawn out of priority order (Particle -> Gimmick -> Projectile -> Enemy -> Player)
    const auto h_part = pool.spawn(EntPoolBucket::Particle,   500u, 1.0f, 2.0f, 1.0f);
    const auto h_gim  = pool.spawn(EntPoolBucket::Gimmick,    400u, 3.0f, 4.0f, 50.0f);
    const auto h_proj = pool.spawn(EntPoolBucket::Projectile, 300u, 5.0f, 6.0f, 10.0f);
    const auto h_enm  = pool.spawn(EntPoolBucket::Enemy,      200u, 7.0f, 8.0f, 80.0f);
    const auto h_plr  = pool.spawn(EntPoolBucket::Player,     100u, 9.0f, 10.0f, 100.0f);

    VJ_CHECK(!h_part.is_null() && !h_gim.is_null() && !h_proj.is_null() && !h_plr.is_null());
    VJ_CHECK(pool.live_count() == 5u);
    VJ_CHECK(pool.count_in_bucket(EntPoolBucket::Player) == 1u);
    VJ_CHECK(pool.count_in_bucket(EntPoolBucket::Enemy) == 1u);
    VJ_CHECK(pool.count_in_bucket(EntPoolBucket::Projectile) == 1u);
    VJ_CHECK(pool.count_in_bucket(EntPoolBucket::Gimmick) == 1u);
    VJ_CHECK(pool.count_in_bucket(EntPoolBucket::Particle) == 1u);

    // 2. Verify strict priority bucket iteration order
    std::vector<EntPoolBucket> visit_order;
    const size_t visited = pool.for_each_by_priority(
        [&visit_order](EntPoolHandle, EntPoolActorData& data) {
            visit_order.push_back(data.bucket);
            data.pos_x += 1.0f;
        }
    );
    VJ_CHECK(visited == 5u);
    VJ_CHECK(visit_order.size() == 5u);
    VJ_CHECK(visit_order[0] == EntPoolBucket::Player);
    VJ_CHECK(visit_order[1] == EntPoolBucket::Enemy);
    VJ_CHECK(visit_order[2] == EntPoolBucket::Projectile);
    VJ_CHECK(visit_order[3] == EntPoolBucket::Gimmick);
    VJ_CHECK(visit_order[4] == EntPoolBucket::Particle);
    VJ_CHECK(pool.get(h_plr)->pos_x == 10.0f);

    // 3. Generational use-after-free rejection
    const uint16_t enemy_slot = h_enm.slot_index;
    const uint16_t enemy_gen  = h_enm.generation;
    VJ_CHECK(pool.destroy(h_enm));
    VJ_CHECK(!pool.is_alive(h_enm));
    VJ_CHECK(pool.get(h_enm) == nullptr);
    VJ_CHECK(!pool.destroy(h_enm)); // Double destroy rejected

    // Re-spawn reuses freed slot with incremented generation
    const auto h_enm2 = pool.spawn(EntPoolBucket::Enemy, 201u, 15.0f, 16.0f, 90.0f);
    VJ_CHECK(h_enm2.slot_index == enemy_slot);
    VJ_CHECK(h_enm2.generation == static_cast<uint16_t>(enemy_gen + 1u));
    VJ_CHECK(h_enm2 != h_enm);
    VJ_CHECK(pool.is_alive(h_enm2));
    VJ_CHECK(!pool.is_alive(h_enm)); // Old handle still rejected!
    VJ_CHECK(pool.get(h_enm) == nullptr);
    VJ_CHECK(pool.get(h_enm2)->archetype_id == 201u);

    // 4. Tick ages & capacity saturation safety
    VJ_CHECK(pool.tick_all_ages() == 5u);
    VJ_CHECK(pool.get(h_plr)->age_frames == 1u);

    std::vector<EntPoolHandle> filler;
    while (pool.live_count() < pool.capacity()) {
        auto h = pool.spawn(EntPoolBucket::Particle, 999u);
        VJ_CHECK(!h.is_null());
        filler.push_back(h);
    }
    VJ_CHECK(pool.live_count() == VjDecompEntityPool::kCapacity);

    // Next spawn must fail gracefully without crashing or reallocating
    const auto h_overflow = pool.spawn(EntPoolBucket::Enemy, 777u);
    VJ_CHECK(h_overflow.is_null());
    const auto st = pool.stats();
    VJ_CHECK(st.spawn_rejections == 1ull);
    VJ_CHECK(st.free_count == 0u);
    VJ_CHECK(st.stale_handle_checks >= 3ull);
    VJ_CHECK(VjDecompEntityPool::bucket_to_string(EntPoolBucket::Gimmick) == "Gimmick");

    pool.reset();
    VJ_CHECK(pool.live_count() == 0u);

    std::cout << "VjDecompEntityPool tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
