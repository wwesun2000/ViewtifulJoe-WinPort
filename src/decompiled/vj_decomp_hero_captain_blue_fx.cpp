#include "decompiled/vj_decomp_hero_captain_blue_fx.hpp"

#include <algorithm>
#include <cmath>

namespace vj::decompiled {

namespace {

inline float dist_2d(float ax, float ay, float bx, float by) noexcept {
    const float dx = ax - bx;
    const float dy = ay - by;
    return std::sqrt(dx * dx + dy * dy);
}

} // namespace

VjDecompHeroCaptainBlueFx::VjDecompHeroCaptainBlueFx(const CapBlueHoverConfig& cfg) noexcept
    : cfg_(cfg) {}

void VjDecompHeroCaptainBlueFx::reset() noexcept {
    vfx_gauge_          = vfx_capacity_;
    altitude_           = 0.0f;
    vel_y_              = 0.0f;
    hovering_           = false;
    burned_out_         = false;
    burnout_frames_     = 0u;
    frame_index_        = 0ull;
    next_entity_id_     = 1u;
    max_chain_recorded_ = 0u;
    orbs_               = {};
    traps_              = {};
}

void VjDecompHeroCaptainBlueFx::set_vfx_capacity(float capacity) noexcept {
    vfx_capacity_ = std::clamp(capacity, 40.0f, 300.0f);
    vfx_gauge_    = std::clamp(vfx_gauge_, 0.0f, vfx_capacity_);
}

void VjDecompHeroCaptainBlueFx::force_vfx_gauge(float value) noexcept {
    vfx_gauge_ = std::clamp(value, 0.0f, vfx_capacity_);
}

void VjDecompHeroCaptainBlueFx::set_altitude(float altitude) noexcept {
    altitude_ = std::clamp(altitude, 0.0f, cfg_.max_hover_altitude);
    vel_y_    = 0.0f;
}

uint32_t VjDecompHeroCaptainBlueFx::active_orb_count() const noexcept {
    uint32_t cnt = 0u;
    for (const auto& orb : orbs_) {
        if (orb.active) ++cnt;
    }
    return cnt;
}

uint32_t VjDecompHeroCaptainBlueFx::active_trap_count() const noexcept {
    uint32_t cnt = 0u;
    for (const auto& trap : traps_) {
        if (trap.armed) ++cnt;
    }
    return cnt;
}

void VjDecompHeroCaptainBlueFx::trigger_burnout() noexcept {
    vfx_gauge_      = 0.0f;
    burned_out_     = true;
    hovering_       = false;
    burnout_frames_ = cfg_.burnout_lockout_frames;
}

uint32_t VjDecompHeroCaptainBlueFx::resolve_shock_chain(
    float origin_x,
    float origin_y,
    int32_t base_damage,
    std::vector<CapBlueEnemyTarget>& enemies,
    int32_t& out_total_damage
) noexcept {
    uint32_t chain_count = 0u;
    std::vector<bool> hit_mask(enemies.size(), false);
    float cur_x = origin_x;
    float cur_y = origin_y;
    float dmg_scale = 1.0f;

    while (chain_count < cfg_.max_chain_targets) {
        size_t best_idx = enemies.size();
        float  best_dist = cfg_.chain_radius + 0.0001f;
        for (size_t i = 0u; i < enemies.size(); ++i) {
            if (hit_mask[i] || !enemies[i].alive) continue;
            const float d = dist_2d(cur_x, cur_y, enemies[i].pos_x, enemies[i].pos_y);
            if (d <= cfg_.chain_radius && d < best_dist) {
                best_dist = d;
                best_idx  = i;
            }
        }
        if (best_idx == enemies.size()) break;

        hit_mask[best_idx] = true;
        auto& target = enemies[best_idx];
        const int32_t dealt = std::max<int32_t>(1, static_cast<int32_t>(std::lround(static_cast<float>(base_damage) * dmg_scale)));
        target.hp -= dealt;
        if (target.hp <= 0) {
            target.hp    = 0;
            target.alive = false;
        }
        const uint32_t hop_stun = std::max<uint32_t>(
            15u,
            static_cast<uint32_t>(static_cast<float>(cfg_.base_stun_frames) * dmg_scale));
        target.stun_frames = std::max<uint32_t>(target.stun_frames, hop_stun);

        out_total_damage += dealt;
        ++chain_count;
        cur_x = target.pos_x;
        cur_y = target.pos_y;
        dmg_scale *= cfg_.chain_damage_falloff;
    }

    if (chain_count > max_chain_recorded_) {
        max_chain_recorded_ = chain_count;
    }
    return chain_count;
}

CapBlueStepResult VjDecompHeroCaptainBlueFx::step_frame(
    const CapBlueStepInput& input,
    std::vector<CapBlueEnemyTarget>& enemies
) noexcept {
    ++frame_index_;
    CapBlueStepResult res{};
    res.frame_index = frame_index_;

    // Tick enemy stun timers
    for (auto& enemy : enemies) {
        if (enemy.stun_frames > 0u) --enemy.stun_frames;
    }

    // 1. Mach-Hover & VFX gauge management
    if (burned_out_) {
        hovering_ = false;
        if (burnout_frames_ > 0u) --burnout_frames_;
        vfx_gauge_ = std::min<float>(vfx_capacity_, vfx_gauge_ + cfg_.burnout_regen_per_frame);
        const float recovery_threshold = vfx_capacity_ * cfg_.burnout_recovery_ratio;
        if (burnout_frames_ == 0u && vfx_gauge_ >= recovery_threshold) {
            burned_out_           = false;
            res.burnout_recovered = true;
        }
    } else if (input.airborne && input.hold_mach_hover) {
        if (vfx_gauge_ > cfg_.hover_vfx_drain_frame) {
            hovering_   = true;
            vfx_gauge_ -= cfg_.hover_vfx_drain_frame;
            const float target_alt = std::clamp(input.desired_altitude, cfg_.min_hover_altitude, cfg_.max_hover_altitude);
            if (altitude_ < cfg_.min_hover_altitude) {
                altitude_ = target_alt;
            } else {
                // Smoothly hold desired hover altitude with zero gravity drop
                altitude_ += (target_alt - altitude_) * 0.25f;
            }
            vel_y_ = 0.0f;
        } else {
            trigger_burnout();
            res.burnout_drop_triggered = true;
        }
    } else {
        hovering_  = false;
        vfx_gauge_ = std::min<float>(vfx_capacity_, vfx_gauge_ + cfg_.vfx_regen_per_frame);
    }

    // Apply gravity whenever airborne and not actively Mach-Hovering
    if (!hovering_ && altitude_ > 0.0f) {
        vel_y_    -= cfg_.gravity_per_frame;
        altitude_ += vel_y_;
        if (altitude_ <= 0.0f) {
            altitude_ = 0.0f;
            vel_y_    = 0.0f;
        }
    }

    // 2. Spawn Homing Thunder Orb
    if (!burned_out_ && input.trigger_thunder_orb) {
        if (vfx_gauge_ >= cfg_.thunder_orb_cost) {
            for (auto& orb : orbs_) {
                if (!orb.active) {
                    uint32_t nearest_id = 0u;
                    float best_d = 1.0e9f;
                    for (const auto& enemy : enemies) {
                        if (!enemy.alive) continue;
                        const float d = dist_2d(input.hero_pos_x, altitude_, enemy.pos_x, enemy.pos_y);
                        if (d < best_d) {
                            best_d     = d;
                            nearest_id = enemy.enemy_id;
                        }
                    }
                    orb.orb_id          = next_entity_id_++;
                    orb.target_enemy_id = nearest_id;
                    orb.pos_x           = input.hero_pos_x;
                    orb.pos_y           = altitude_;
                    orb.speed_per_frame = 0.45f;
                    orb.base_damage     = 24;
                    orb.ttl_frames      = 120u;
                    orb.active          = true;
                    vfx_gauge_         -= cfg_.thunder_orb_cost;
                    ++res.orbs_spawned;
                    break;
                }
            }
        } else {
            trigger_burnout();
            res.burnout_drop_triggered = true;
        }
    }

    // 3. Arm Shock Trap
    if (!burned_out_ && input.trigger_shock_trap) {
        if (vfx_gauge_ >= cfg_.shock_trap_cost) {
            for (auto& trap : traps_) {
                if (!trap.armed) {
                    trap.trap_id         = next_entity_id_++;
                    trap.pos_x           = input.hero_pos_x;
                    trap.pos_y           = altitude_;
                    trap.trigger_radius  = 2.5f;
                    trap.base_damage     = 30;
                    trap.lifetime_frames = 240u;
                    trap.armed           = true;
                    vfx_gauge_          -= cfg_.shock_trap_cost;
                    ++res.traps_armed;
                    break;
                }
            }
        } else {
            trigger_burnout();
            res.burnout_drop_triggered = true;
        }
    }

    // 4. Advance Homing Thunder Orbs
    for (auto& orb : orbs_) {
        if (!orb.active) continue;
        if (orb.ttl_frames == 0u) {
            orb.active = false;
            continue;
        }
        --orb.ttl_frames;

        CapBlueEnemyTarget* locked = nullptr;
        for (auto& enemy : enemies) {
            if (enemy.alive && enemy.enemy_id == orb.target_enemy_id) {
                locked = &enemy;
                break;
            }
        }
        if (!locked) {
            // Re-acquire closest live target
            float best_d = 1.0e9f;
            for (auto& enemy : enemies) {
                if (!enemy.alive) continue;
                const float d = dist_2d(orb.pos_x, orb.pos_y, enemy.pos_x, enemy.pos_y);
                if (d < best_d) {
                    best_d = d;
                    locked = &enemy;
                }
            }
            if (locked) orb.target_enemy_id = locked->enemy_id;
        }

        if (locked) {
            const float dx = locked->pos_x - orb.pos_x;
            const float dy = locked->pos_y - orb.pos_y;
            const float d  = std::sqrt(dx * dx + dy * dy);
            if (d <= orb.speed_per_frame + 0.35f) {
                orb.pos_x  = locked->pos_x;
                orb.pos_y  = locked->pos_y;
                orb.active = false;
                ++res.orbs_detonated;
                int32_t orb_dmg = 0;
                const uint32_t ch = resolve_shock_chain(orb.pos_x, orb.pos_y, orb.base_damage, enemies, orb_dmg);
                res.last_chain_count       = std::max<uint32_t>(res.last_chain_count, ch);
                res.total_lightning_damage += orb_dmg;
            } else {
                orb.pos_x += (dx / d) * orb.speed_per_frame;
                orb.pos_y += (dy / d) * orb.speed_per_frame;
            }
        }
    }

    // 5. Evaluate Armed Shock Traps
    for (auto& trap : traps_) {
        if (!trap.armed) continue;
        if (trap.lifetime_frames == 0u) {
            trap.armed = false;
            continue;
        }
        --trap.lifetime_frames;

        bool triggered = false;
        for (const auto& enemy : enemies) {
            if (enemy.alive && dist_2d(trap.pos_x, trap.pos_y, enemy.pos_x, enemy.pos_y) <= trap.trigger_radius) {
                triggered = true;
                break;
            }
        }
        if (triggered) {
            trap.armed = false;
            ++res.traps_triggered;
            int32_t trap_dmg = 0;
            const uint32_t ch = resolve_shock_chain(trap.pos_x, trap.pos_y, trap.base_damage, enemies, trap_dmg);
            res.last_chain_count       = std::max<uint32_t>(res.last_chain_count, ch);
            res.total_lightning_damage += trap_dmg;
        }
    }

    res.altitude          = altitude_;
    res.vertical_velocity = vel_y_;
    res.hovering          = hovering_;
    res.grounded          = (altitude_ <= 0.0001f);
    res.vfx_gauge         = vfx_gauge_;
    res.burned_out        = burned_out_;
    return res;
}

} // namespace vj::decompiled
