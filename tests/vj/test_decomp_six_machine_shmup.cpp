#include "vj_decomp_six_machine_shmup.hpp"

#include <iostream>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_EXPECT(expr) check((expr), #expr, __LINE__)

} // namespace

int main() {
    using namespace vj::decompiled;

    VjDecompSixMachineShmup shmup;

    // 1. Episode 1 City Tunnel: Slow missile homing lock-on & salvo launch
    shmup.reset(SixShmupEpisode::Episode1_CityTunnel);
    shmup.spawn_target(1u, 10.0f,  2.0f, 40.0f);
    shmup.spawn_target(2u, 12.0f, -2.0f, 40.0f);
    shmup.spawn_target(3u, 14.0f,  0.0f, 40.0f);

    SixShmupFrameInput lock_in{};
    lock_in.slow_active = true;
    (void)shmup.step_frame(lock_in);
    (void)shmup.step_frame(lock_in);
    const SixShmupSnapshot locked_snap = shmup.step_frame(lock_in);
    VJ_EXPECT(locked_snap.locked_target_count == 3u);
    VJ_EXPECT(locked_snap.episode == SixShmupEpisode::Episode1_CityTunnel);
    VJ_EXPECT(locked_snap.form == SixShmupForm::JetFighter);

    SixShmupFrameInput salvo_in{};
    salvo_in.fire_missiles = true;
    const SixShmupSnapshot salvo_snap = shmup.step_frame(salvo_in);
    VJ_EXPECT(salvo_snap.missiles_launched == 3u);
    VJ_EXPECT(salvo_snap.locked_target_count == 0u);
    VJ_EXPECT(salvo_snap.missile_cooldown_fr == VjDecompSixMachineShmup::kMissileCooldownFrames);
    VJ_EXPECT(salvo_snap.v_points >= 450u);
    for (const auto& t : shmup.targets()) {
        VJ_EXPECT(!t.alive);
    }

    // 2. Episode 4 Prison Escape: Barrel Roll i-frames evasion vs unprotected hit
    shmup.reset(SixShmupEpisode::Episode4_PrisonEscape);
    SixShmupHazard hz1{10u, 0.2f, 0.0f, -20.0f, 0.0f, 0.6f, 20.0f, true};
    shmup.spawn_hazard(hz1);

    SixShmupFrameInput roll_in{};
    roll_in.barrel_roll_trig = true;
    const SixShmupSnapshot roll_snap = shmup.step_frame(roll_in);
    VJ_EXPECT(roll_snap.barrel_roll_iframes == VjDecompSixMachineShmup::kBarrelRollIFrames);
    VJ_EXPECT(roll_snap.hazards_evaded == 1u);
    VJ_EXPECT(roll_snap.hits_taken == 0u);
    VJ_EXPECT(roll_snap.hull_hp == 100.0f);

    // Let barrel roll i-frames expire, then take an unprotected hit
    for (uint32_t i = 0u; i < VjDecompSixMachineShmup::kBarrelRollCooldownFr + 2u; ++i) {
        (void)shmup.step_frame(SixShmupFrameInput{});
    }
    SixShmupHazard hz2{11u, 0.2f, 0.0f, -20.0f, 0.0f, 0.6f, 25.0f, true};
    shmup.spawn_hazard(hz2);
    const SixShmupSnapshot hit_snap = shmup.step_frame(SixShmupFrameInput{});
    VJ_EXPECT(hit_snap.hits_taken == 1u);
    VJ_EXPECT(hit_snap.hull_hp == 75.0f);

    // 3. Mach Speed twin vulcan overdrive -> Overheat lockout -> Cooldown resume
    SixShmupFrameInput fire_in{};
    fire_in.mach_speed_active = true;
    fire_in.fire_vulcan       = true;
    bool hit_overheat = false;
    for (int i = 0; i < 12; ++i) {
        const SixShmupSnapshot fs = shmup.step_frame(fire_in);
        if (fs.vulcan_overheated) {
            hit_overheat = true;
            break;
        }
    }
    VJ_EXPECT(hit_overheat);
    const uint32_t shots_at_overheat = shmup.snapshot().vulcan_shots_fired;
    VJ_EXPECT(shmup.snapshot().overdrive_shots > 0u);

    // Firing while overheated must NOT fire additional shots
    const SixShmupSnapshot locked_fire = shmup.step_frame(fire_in);
    VJ_EXPECT(locked_fire.vulcan_overheated);
    VJ_EXPECT(locked_fire.vulcan_shots_fired == shots_at_overheat);

    // Cooldown frames drop heat below resume ceiling (30.0f)
    for (int i = 0; i < 15; ++i) {
        (void)shmup.step_frame(SixShmupFrameInput{});
    }
    VJ_EXPECT(!shmup.snapshot().vulcan_overheated);
    VJ_EXPECT(shmup.snapshot().vulcan_heat <= VjDecompSixMachineShmup::kOverheatResumeCeiling);

    // 4. Episode 7 Orbital Omni-Six Boss Rail-Shooter Phases + Six Majin Mech Transformation
    shmup.reset(SixShmupEpisode::Episode7_OrbitalOmniSix);
    shmup.engage_omni_six_boss(600.0f);
    VJ_EXPECT(shmup.snapshot().boss.phase == SixShmupBossPhase::Phase1_ArmorHull);

    // Transform into Six Majin Mech and lock 6 Slow missiles repeatedly until defeated
    SixShmupFrameInput tf_in{};
    tf_in.transform_mech = true;
    const SixShmupSnapshot tf_snap = shmup.step_frame(tf_in);
    VJ_EXPECT(tf_snap.form == SixShmupForm::SixMajinMech);
    VJ_EXPECT(VjDecompSixMachineShmup::form_to_string(tf_snap.form) == "SixMajinMech");

    bool saw_phase2 = false;
    bool saw_phase3 = false;
    for (int cycle = 0; cycle < 10 && shmup.snapshot().boss.phase != SixShmupBossPhase::Defeated; ++cycle) {
        // Wait out missile cooldown
        for (uint32_t c = 0u; c < VjDecompSixMachineShmup::kMissileCooldownFrames; ++c) {
            (void)shmup.step_frame(SixShmupFrameInput{});
        }
        // Acquire 3 Slow locks on Omni-Six
        for (int k = 0; k < 3; ++k) {
            (void)shmup.step_frame(lock_in);
        }
        const SixShmupSnapshot bs = shmup.step_frame(salvo_in);
        if (bs.boss.phase == SixShmupBossPhase::Phase2_CoreExposed) saw_phase2 = true;
        if (bs.boss.phase == SixShmupBossPhase::Phase3_FinalBarrage) saw_phase3 = true;
    }

    const SixShmupSnapshot end_snap = shmup.snapshot();
    VJ_EXPECT(saw_phase2 || end_snap.boss.phase_transitions >= 2u);
    VJ_EXPECT(saw_phase3 || end_snap.boss.phase_transitions >= 2u);
    VJ_EXPECT(end_snap.boss.phase == SixShmupBossPhase::Defeated);
    VJ_EXPECT(end_snap.boss.hp == 0.0f);
    VJ_EXPECT(VjDecompSixMachineShmup::boss_phase_to_string(end_snap.boss.phase) == "Defeated");

    std::cout << "[test_decomp_six_machine_shmup] assertions=" << g_assertions
              << " failures=" << g_failures << "\n";
    return (g_failures == 0) ? 0 : 1;
}
