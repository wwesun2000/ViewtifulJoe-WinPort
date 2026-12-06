#include "decompiled/vj_decomp_destructible_props_fsm.hpp"

#include <cmath>

namespace vj::decompiled {

VjDecompDestructiblePropsFsm::VjDecompDestructiblePropsFsm(const PropFsmConfig& config)
    : config_(config) {}

void VjDecompDestructiblePropsFsm::reset() {
    props_.clear();
    frame_index_ = 0ull;
    total_detonations_ = 0ull;
    total_chain_reactions_ = 0u;
    total_switches_activated_ = 0u;
}

bool VjDecompDestructiblePropsFsm::is_slow_mode(VfxMode mode) noexcept {
    return mode == VfxMode::Slow || mode == VfxMode::SlowZoom;
}

bool VjDecompDestructiblePropsFsm::is_zoom_mode(VfxMode mode) noexcept {
    return mode == VfxMode::ZoomIn || mode == VfxMode::SlowZoom || mode == VfxMode::MachZoom;
}

bool VjDecompDestructiblePropsFsm::is_mach_mode(VfxMode mode) noexcept {
    return mode == VfxMode::MachSpeed || mode == VfxMode::MachZoom;
}

bool VjDecompDestructiblePropsFsm::aabb_overlap_25d(const ColSolveAabb& a, const ColSolveAabb& b) noexcept {
    return (a.lo_x <= b.hi_x && a.hi_x >= b.lo_x) &&
           (a.lo_y <= b.hi_y && a.hi_y >= b.lo_y) &&
           (a.lo_z <= b.hi_z && a.hi_z >= b.lo_z);
}

ColSolveAabb VjDecompDestructiblePropsFsm::bounds_for_prop(const PropFsmEntity& prop) noexcept {
    ColSolveAabb box{};
    box.lo_x = prop.pos_x - prop.half_extent;
    box.hi_x = prop.pos_x + prop.half_extent;
    box.lo_y = prop.pos_y - prop.half_extent;
    box.hi_y = prop.pos_y + prop.half_extent;
    box.lo_z = prop.pos_z - prop.half_extent;
    box.hi_z = prop.pos_z + prop.half_extent;
    return box;
}

PropFsmEntity* VjDecompDestructiblePropsFsm::find_prop_mut(uint32_t prop_id) noexcept {
    for (auto& p : props_) {
        if (p.prop_id == prop_id) {
            return &p;
        }
    }
    return nullptr;
}

const PropFsmEntity* VjDecompDestructiblePropsFsm::find_prop(uint32_t prop_id) const noexcept {
    for (const auto& p : props_) {
        if (p.prop_id == prop_id) {
            return &p;
        }
    }
    return nullptr;
}

bool VjDecompDestructiblePropsFsm::spawn_barrel(
    uint32_t prop_id,
    float x,
    float y,
    float z,
    float blast_radius,
    int32_t damage
) {
    if (prop_id == 0u || find_prop_mut(prop_id) != nullptr) {
        return false;
    }
    PropFsmEntity ent{};
    ent.prop_id = prop_id;
    ent.kind = PropFsmKind::ExplosiveBarrel;
    ent.state = PropFsmState::Intact;
    ent.pos_x = x;
    ent.pos_y = y;
    ent.pos_z = z;
    ent.half_extent = 1.0f;
    ent.hp = 30;
    ent.fuse_frames_left = 0.0f;
    ent.base_blast_radius = (blast_radius > 0.5f) ? blast_radius : 4.5f;
    ent.base_blast_damage = (damage > 0) ? damage : 60;
    props_.push_back(ent);
    return true;
}

bool VjDecompDestructiblePropsFsm::spawn_shocking_pink(
    uint32_t prop_id,
    float x,
    float y,
    float z,
    float fuse_frames,
    float blast_radius,
    int32_t damage
) {
    if (prop_id == 0u || find_prop_mut(prop_id) != nullptr) {
        return false;
    }
    PropFsmEntity ent{};
    ent.prop_id = prop_id;
    ent.kind = PropFsmKind::ShockingPinkBomb;
    ent.state = PropFsmState::Armed;
    ent.pos_x = x;
    ent.pos_y = y;
    ent.pos_z = z;
    ent.half_extent = 0.75f;
    ent.hp = 10;
    ent.fuse_frames_left = (fuse_frames > 0.0f) ? fuse_frames : 60.0f;
    ent.base_blast_radius = (blast_radius > 0.5f) ? blast_radius : 5.0f;
    ent.base_blast_damage = (damage > 0) ? damage : 80;
    props_.push_back(ent);
    return true;
}

bool VjDecompDestructiblePropsFsm::spawn_launchable_prop(
    uint32_t prop_id,
    PropFsmKind kind,
    float x,
    float y,
    float z
) {
    if (prop_id == 0u || find_prop_mut(prop_id) != nullptr) {
        return false;
    }
    if (kind != PropFsmKind::FlyingCar && kind != PropFsmKind::FireHydrant) {
        return false;
    }
    PropFsmEntity ent{};
    ent.prop_id = prop_id;
    ent.kind = kind;
    ent.state = PropFsmState::Intact;
    ent.pos_x = x;
    ent.pos_y = y;
    ent.pos_z = z;
    ent.half_extent = (kind == PropFsmKind::FlyingCar) ? 2.0f : 0.8f;
    ent.hp = (kind == PropFsmKind::FlyingCar) ? 80 : 40;
    ent.base_blast_radius = (kind == PropFsmKind::FlyingCar) ? 3.5f : 2.0f;
    ent.base_blast_damage = (kind == PropFsmKind::FlyingCar) ? 75 : 45;
    props_.push_back(ent);
    return true;
}

bool VjDecompDestructiblePropsFsm::spawn_catapult_switch(uint32_t prop_id, float x, float y, float z) {
    if (prop_id == 0u || find_prop_mut(prop_id) != nullptr) {
        return false;
    }
    PropFsmEntity ent{};
    ent.prop_id = prop_id;
    ent.kind = PropFsmKind::CatapultSwitch;
    ent.state = PropFsmState::Intact;
    ent.pos_x = x;
    ent.pos_y = y;
    ent.pos_z = z;
    ent.half_extent = 1.0f;
    ent.hp = 9999;
    props_.push_back(ent);
    return true;
}

bool VjDecompDestructiblePropsFsm::strike_prop(
    uint32_t prop_id,
    int32_t damage,
    VfxMode vfx_mode,
    float dir_x
) noexcept {
    PropFsmEntity* p = find_prop_mut(prop_id);
    if (p == nullptr || p->state == PropFsmState::Detonated || p->state == PropFsmState::Destroyed) {
        return false;
    }

    const float sign_x = (dir_x < 0.0f) ? -1.0f : 1.0f;

    switch (p->kind) {
        case PropFsmKind::ExplosiveBarrel:
            p->hp -= (damage > 0 ? damage : 10);
            if (p->hp <= 0) {
                p->state = PropFsmState::Armed;
                p->fuse_frames_left = 0.0f; // Detonates on next step_frame
            } else {
                p->state = PropFsmState::Armed;
                if (p->fuse_frames_left <= 0.0f) {
                    p->fuse_frames_left = 15.0f;
                }
            }
            return true;

        case PropFsmKind::ShockingPinkBomb:
            // Striking a Shocking Pink bomb knocks it horizontally and arms/shortens fuse if non-Slow
            p->vel_x = sign_x * (is_mach_mode(vfx_mode) ? config_.mach_launch_speed_x : 6.0f);
            p->state = PropFsmState::Armed;
            return true;

        case PropFsmKind::FlyingCar:
        case PropFsmKind::FireHydrant:
            if (is_mach_mode(vfx_mode)) {
                p->state = PropFsmState::Launched;
                p->vel_x = sign_x * config_.mach_launch_speed_x;
                p->vel_y = config_.mach_launch_speed_y;
                return true;
            }
            p->hp -= (damage > 0 ? damage : 10);
            if (p->hp <= 0) {
                p->state = PropFsmState::Destroyed;
            }
            return true;

        case PropFsmKind::CatapultSwitch:
            if (!p->switch_triggered) {
                p->switch_triggered = true;
                p->state = PropFsmState::Activated;
                ++total_switches_activated_;
            }
            return true;

        default:
            return false;
    }
}

void VjDecompDestructiblePropsFsm::resolve_detonation_queue(
    std::vector<uint32_t>& queue,
    VfxMode vfx_mode,
    const std::vector<ColSolveBoxEntity>& external_targets,
    PropFsmStepSummary& summary
) {
    const bool zoom_active = is_zoom_mode(vfx_mode);
    size_t head = 0u;

    while (head < queue.size()) {
        const uint32_t src_id = queue[head++];
        PropFsmEntity* src = find_prop_mut(src_id);
        if (src == nullptr || src->state == PropFsmState::Detonated || src->state == PropFsmState::Destroyed) {
            continue;
        }

        src->state = PropFsmState::Detonated;
        ++total_detonations_;
        ++summary.detonations_count;
        if (src->chain_depth > summary.max_chain_reached) {
            summary.max_chain_reached = src->chain_depth;
        }

        const float radius_scale = zoom_active ? config_.zoom_blast_radius_scale : 1.0f;
        const float dmg_scale = zoom_active ? config_.zoom_blast_damage_scale : 1.0f;
        const float eff_radius = src->base_blast_radius * radius_scale;
        const int32_t eff_damage = static_cast<int32_t>(std::lround(static_cast<float>(src->base_blast_damage) * dmg_scale));

        PropFsmDetonationEvent ev{};
        ev.source_prop_id = src->prop_id;
        ev.source_kind = src->kind;
        ev.origin_x = src->pos_x;
        ev.origin_y = src->pos_y;
        ev.effective_radius = eff_radius;
        ev.effective_damage = eff_damage;
        ev.chain_depth = src->chain_depth;

        const float r_sq = eff_radius * eff_radius;

        // Check chain propagation to other props
        for (auto& other : props_) {
            if (other.prop_id == src->prop_id) {
                continue;
            }
            if (other.state == PropFsmState::Detonated || other.state == PropFsmState::Destroyed) {
                continue;
            }
            const float dx = other.pos_x - src->pos_x;
            const float dy = other.pos_y - src->pos_y;
            const float dist_sq = dx * dx + dy * dy;
            if (dist_sq > r_sq) {
                continue;
            }

            if (other.kind == PropFsmKind::ExplosiveBarrel || other.kind == PropFsmKind::ShockingPinkBomb) {
                if (src->chain_depth < config_.max_chain_depth) {
                    other.chain_depth = src->chain_depth + 1u;
                    other.fuse_frames_left = 0.0f;
                    other.state = PropFsmState::Armed;
                    queue.push_back(other.prop_id);
                    ++ev.props_chained;
                    ++total_chain_reactions_;
                }
            } else if (other.kind == PropFsmKind::CatapultSwitch) {
                if (!other.switch_triggered) {
                    other.switch_triggered = true;
                    other.state = PropFsmState::Activated;
                    ++ev.switches_toggled;
                    ++summary.switches_activated;
                    ++total_switches_activated_;
                }
            } else if (other.kind == PropFsmKind::FlyingCar || other.kind == PropFsmKind::FireHydrant) {
                other.hp -= eff_damage;
                if (other.hp <= 0) {
                    other.state = PropFsmState::Destroyed;
                }
            }
        }

        // Check external actors in blast radius
        for (const auto& actor : external_targets) {
            if (!actor.active) {
                continue;
            }
            const float cx = 0.5f * (actor.bounds.lo_x + actor.bounds.hi_x);
            const float cy = 0.5f * (actor.bounds.lo_y + actor.bounds.hi_y);
            const float dx = cx - src->pos_x;
            const float dy = cy - src->pos_y;
            if ((dx * dx + dy * dy) <= r_sq) {
                ++ev.actors_hit;
            }
        }

        summary.detonation_events.push_back(ev);
    }
}

PropFsmStepSummary VjDecompDestructiblePropsFsm::step_frame(
    VfxMode vfx_mode,
    const std::vector<ColSolveBoxEntity>& external_targets
) {
    ++frame_index_;
    PropFsmStepSummary summary{};
    summary.frame_index = frame_index_;
    summary.vfx_mode = vfx_mode;

    const float fuse_tick = is_slow_mode(vfx_mode) ? config_.slow_fuse_rate_scale : 1.0f;
    const float motion_scale = is_slow_mode(vfx_mode) ? 0.35f : 1.0f;

    std::vector<uint32_t> detonate_queue{};

    for (auto& p : props_) {
        if (p.state == PropFsmState::Detonated || p.state == PropFsmState::Destroyed) {
            continue;
        }

        if (p.state == PropFsmState::Armed) {
            p.pos_x += p.vel_x * motion_scale;
            p.vel_x *= 0.85f;
            p.fuse_frames_left -= fuse_tick;
            if (p.fuse_frames_left <= 0.0f) {
                p.fuse_frames_left = 0.0f;
                detonate_queue.push_back(p.prop_id);
            }
        } else if (p.state == PropFsmState::Launched) {
            p.pos_x += p.vel_x * motion_scale;
            p.pos_y += p.vel_y * motion_scale;
            p.vel_y -= config_.gravity_per_frame * motion_scale;

            const ColSolveAabb prop_box = bounds_for_prop(p);
            bool impacted = false;

            for (auto& other : props_) {
                if (other.prop_id == p.prop_id) {
                    continue;
                }
                if (other.state == PropFsmState::Detonated || other.state == PropFsmState::Destroyed) {
                    continue;
                }
                if (!aabb_overlap_25d(prop_box, bounds_for_prop(other))) {
                    continue;
                }
                impacted = true;
                if (other.kind == PropFsmKind::ExplosiveBarrel || other.kind == PropFsmKind::ShockingPinkBomb) {
                    other.fuse_frames_left = 0.0f;
                    other.state = PropFsmState::Armed;
                    detonate_queue.push_back(other.prop_id);
                } else if (other.kind == PropFsmKind::CatapultSwitch && !other.switch_triggered) {
                    other.switch_triggered = true;
                    other.state = PropFsmState::Activated;
                    ++summary.switches_activated;
                    ++total_switches_activated_;
                }
            }

            if (p.pos_y <= config_.floor_y) {
                p.pos_y = config_.floor_y;
                impacted = true;
            }

            if (impacted) {
                p.vel_x = 0.0f;
                p.vel_y = 0.0f;
                p.state = PropFsmState::Destroyed;
                ++summary.launched_impacts;
            }
        }
    }

    if (!detonate_queue.empty()) {
        resolve_detonation_queue(detonate_queue, vfx_mode, external_targets, summary);
    }

    return summary;
}

size_t VjDecompDestructiblePropsFsm::active_prop_count() const noexcept {
    size_t count = 0u;
    for (const auto& p : props_) {
        if (p.state != PropFsmState::Detonated && p.state != PropFsmState::Destroyed) {
            ++count;
        }
    }
    return count;
}

} // namespace vj::decompiled
