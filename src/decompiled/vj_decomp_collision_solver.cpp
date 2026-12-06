#include "vj_decomp_collision_solver.hpp"

#include <algorithm>
#include <cmath>

namespace vj::decompiled {

void VjDecompCollisionSolver::reset() noexcept {
    hitstop_frames_left_ = 0u;
    total_reflections_   = 0ull;
}

bool VjDecompCollisionSolver::overlaps_aabb_25d(const ColSolveAabb& a, const ColSolveAabb& b) noexcept {
    if (a.hi_x < b.lo_x || a.lo_x > b.hi_x) return false;
    if (a.hi_y < b.lo_y || a.lo_y > b.hi_y) return false;
    if (a.hi_z < b.lo_z || a.lo_z > b.hi_z) return false;
    return true;
}

ColSolveSweepHit VjDecompCollisionSolver::sweep_aabb_against_target(
    const ColSolveAabb& moving_box,
    float dx,
    float dy,
    const ColSolveAabb& target_box,
    uint32_t target_id
) noexcept {
    ColSolveSweepHit res{};
    res.entity_id = target_id;

    // Z-lane must overlap for a 2.5D interaction to occur
    if (moving_box.hi_z < target_box.lo_z || moving_box.lo_z > target_box.hi_z) {
        return res;
    }

    if (overlaps_aabb_25d(moving_box, target_box)) {
        res.hit = true;
        res.toi = 0.0f;
        return res;
    }

    float t_enter = 0.0f;
    float t_exit  = 1.0f;

    auto slab_axis = [&](float m_lo, float m_hi, float d, float t_lo, float t_hi) noexcept -> bool {
        if (std::fabs(d) < 1e-6f) {
            return !(m_hi < t_lo || m_lo > t_hi);
        }
        float inv_d = 1.0f / d;
        float t0    = (t_lo - m_hi) * inv_d;
        float t1    = (t_hi - m_lo) * inv_d;
        if (t0 > t1) {
            const float tmp = t0;
            t0 = t1;
            t1 = tmp;
        }
        if (t0 > t_enter) t_enter = t0;
        if (t1 < t_exit)  t_exit  = t1;
        return t_enter <= t_exit;
    };

    if (!slab_axis(moving_box.lo_x, moving_box.hi_x, dx, target_box.lo_x, target_box.hi_x)) {
        return res;
    }
    if (!slab_axis(moving_box.lo_y, moving_box.hi_y, dy, target_box.lo_y, target_box.hi_y)) {
        return res;
    }

    if (t_enter >= 0.0f && t_enter <= 1.0f) {
        res.hit = true;
        res.toi = t_enter;
    }
    return res;
}

std::vector<uint32_t> VjDecompCollisionSolver::query_overlapping_targets(
    const ColSolveAabb& hitbox,
    ColSolveFaction attacker_faction,
    const std::vector<ColSolveBoxEntity>& hurtboxes
) {
    struct Candidate {
        uint32_t id   = 0u;
        float    dist = 0.0f;
    };

    const float hit_cx = 0.5f * (hitbox.lo_x + hitbox.hi_x);
    std::vector<Candidate> hits;
    for (const auto& hb : hurtboxes) {
        if (!hb.active || hb.faction == attacker_faction) {
            continue;
        }
        if (overlaps_aabb_25d(hitbox, hb.bounds)) {
            const float hb_cx = 0.5f * (hb.bounds.lo_x + hb.bounds.hi_x);
            hits.push_back(Candidate{hb.entity_id, std::fabs(hb_cx - hit_cx)});
        }
    }

    std::sort(hits.begin(), hits.end(), [](const Candidate& a, const Candidate& b) {
        if (std::fabs(a.dist - b.dist) > 1e-4f) {
            return a.dist < b.dist;
        }
        return a.id < b.id;
    });

    std::vector<uint32_t> ordered_ids;
    ordered_ids.reserve(hits.size());
    for (const auto& c : hits) {
        ordered_ids.push_back(c.id);
    }
    return ordered_ids;
}

bool VjDecompCollisionSolver::try_reflect_projectile(
    ColSolveProjectile& proj,
    const ColSolveAabb& hero_punch_box,
    bool slow_active,
    bool zoom_active
) noexcept {
    if (!proj.active || proj.owner != ColSolveFaction::Enemy || !slow_active) {
        return false;
    }

    ColSolveAabb pbox{};
    pbox.lo_x = proj.pos_x - proj.half_extent;
    pbox.hi_x = proj.pos_x + proj.half_extent;
    pbox.lo_y = proj.pos_y - proj.half_extent;
    pbox.hi_y = proj.pos_y + proj.half_extent;
    pbox.lo_z = proj.pos_z - proj.half_extent;
    pbox.hi_z = proj.pos_z + proj.half_extent;

    if (!overlaps_aabb_25d(pbox, hero_punch_box)) {
        return false;
    }

    // Flip ownership Enemy -> Hero, invert velocity with 1.8x speed boost, amplify damage, trigger hit-stop
    proj.owner     = ColSolveFaction::Hero;
    proj.vel_x     = -proj.vel_x * 1.8f;
    proj.vel_y     = -proj.vel_y * 1.5f;
    proj.damage    = zoom_active ? ((proj.damage * 250) / 100) : ((proj.damage * 180) / 100);
    proj.reflected = true;
    ++total_reflections_;
    trigger_hitstop(zoom_active ? 8u : 5u);
    return true;
}

ColSolvePlatformSnap VjDecompCollisionSolver::resolve_platform_snap(
    float x,
    float prev_foot_y,
    float next_foot_y,
    float vel_y,
    const std::vector<ColSolvePlatform>& platforms
) noexcept {
    ColSolvePlatformSnap snap{};
    snap.snapped_y = next_foot_y;

    for (const auto& plat : platforms) {
        if (x < plat.lo_x || x > plat.hi_x) {
            continue;
        }
        if (plat.one_way) {
            // One-way platform only catches descending motion crossing top_y from above
            if (vel_y <= 0.0f && prev_foot_y >= plat.top_y && next_foot_y <= plat.top_y) {
                if (!snap.landed || plat.top_y > snap.snapped_y) {
                    snap.landed    = true;
                    snap.snapped_y = plat.top_y;
                }
            }
        } else {
            // Solid floor clamps any penetration below top_y
            if (next_foot_y <= plat.top_y) {
                if (!snap.landed || plat.top_y > snap.snapped_y) {
                    snap.landed    = true;
                    snap.snapped_y = plat.top_y;
                }
            }
        }
    }

    return snap;
}

void VjDecompCollisionSolver::trigger_hitstop(uint32_t frames) noexcept {
    if (frames > hitstop_frames_left_) {
        hitstop_frames_left_ = frames;
    }
}

bool VjDecompCollisionSolver::step_hitstop_frame() noexcept {
    if (hitstop_frames_left_ > 0u) {
        --hitstop_frames_left_;
        return true;
    }
    return false;
}

} // namespace vj::decompiled
