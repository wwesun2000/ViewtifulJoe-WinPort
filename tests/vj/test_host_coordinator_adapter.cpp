#include "vj_host_coordinator_adapter.hpp"
#include "vj_ppc_runtime.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_pass = 0;
int g_fail = 0;

void check_true(bool cond, const char* msg) {
    if (cond) {
        ++g_pass;
    } else {
        ++g_fail;
        std::cerr << "[FAIL] " << msg << "\n";
    }
}

void check_near(float a, float b, float eps, const char* msg) {
    const bool ok = std::isfinite(a) && std::isfinite(b) && std::fabs(a - b) <= eps;
    if (ok) {
        ++g_pass;
    } else {
        ++g_fail;
        std::cerr << "[FAIL] " << msg << " (got=" << a << ", expected=" << b << ")\n";
    }
}

} // namespace

int main() {
    using namespace vj::runtime;

    Memory mem;
    constexpr uint32_t kAspectMainVa = 0x801F6880u;
    constexpr float    kAspect4x3    = 4.0f / 3.0f;
    constexpr float    kAspect16x9   = 16.0f / 9.0f;
    check_true(mem.write_f32(kAspectMainVa, kAspect4x3), "seed 4:3 aspect at 0x801F6880");

    HostCoordinatorAdapterConfig cfg{};
    cfg.active_game_id = "GVFJ08";
    cfg.watchdog_timeout_ms = 500ull;
    cfg.mount_mods_on_boot = false;

    VjHostCoordinatorAdapter adapter(cfg);

    uint32_t boot_cb_calls     = 0u;
    uint32_t reset_cb_calls    = 0u;
    uint32_t step_cb_calls     = 0u;
    uint32_t watchdog_cb_calls = 0u;
    uint32_t shutdown_cb_calls = 0u;
    uint64_t last_wd_stalled   = 0ull;

    HostLifecycleCallbacks cbs{};
    cbs.on_boot = [&](const std::string& /*iso*/, std::string& msg) -> bool {
        ++boot_cb_calls;
        msg = "synthetic_boot_ok";
        return true;
    };
    cbs.on_reset = [&](std::string& msg) -> bool {
        ++reset_cb_calls;
        msg = "synthetic_reset_ok";
        return true;
    };
    cbs.on_frame_step = [&](uint64_t /*idx*/, uint32_t /*vfx*/) -> bool {
        ++step_cb_calls;
        return true;
    };
    cbs.on_watchdog_trip = [&](const HostLifeWatchdogEvent& ev) {
        ++watchdog_cb_calls;
        last_wd_stalled = ev.stalled_ms;
    };
    cbs.on_shutdown = [&]() {
        ++shutdown_cb_calls;
    };
    cbs.read_mem = [&](uint32_t addr, uint8_t* dst, size_t len) -> bool {
        return mem.read_bytes(addr, dst, len);
    };
    cbs.write_mem = [&](uint32_t addr, const uint8_t* src, size_t len) -> bool {
        return mem.write_bytes(addr, src, len);
    };
    adapter.set_callbacks(std::move(cbs));

    // ---- 1. Boot Sequence (Unloaded -> Probing -> Booted -> Running) ----
    check_true(adapter.supervisor().state() == HostLifeState::Unloaded, "initial state Unloaded");
    const HostAdapterBootReport boot_rep = adapter.boot();
    check_true(boot_rep.ok, "boot report ok");
    check_true(boot_rep.host_booted && boot_cb_calls == 1u, "boot callback invoked once");
    check_true(boot_rep.coordinator_init.ok && adapter.coordinator().is_initialized(), "coordinator initialized");
    check_true(adapter.supervisor().state() == HostLifeState::Running, "supervisor transitioned to Running");

    // ---- 2. Mod FST Override & Path Traversal Rejection ----
    const std::vector<uint8_t> low_prio_payload  = { 0x41u, 0x42u, 0x43u };
    const std::vector<uint8_t> high_prio_payload = { 0x56u, 0x4Au, 0x31u, 0x36u };
    check_true(adapter.add_memory_fst_override("core/st000mes.eff", low_prio_payload, 5), "add priority-5 override");
    check_true(adapter.add_memory_fst_override("/core/st000mes.eff", high_prio_payload, 20), "add priority-20 override");

    const IsoFstModLookupResult lookup_ok = adapter.resolve_fst_path("/core/st000mes.eff");
    check_true(lookup_ok.found && lookup_ok.from_override, "resolved mod FST override");
    check_true(lookup_ok.priority == 20 && lookup_ok.size_bytes == 4u, "highest priority override wins");

    const IsoFstModLookupResult lookup_bad = adapter.resolve_fst_path("../secret.bin");
    check_true(!lookup_bad.found && lookup_bad.rejected_unsafe, "path traversal rejected safely");

    // ---- 3. Bounds-Checked Hotpatch Application & Rejection ----
    ModPatchBundle good_patch{};
    good_patch.patch_id = "widescreen_16x9_aspect";
    good_patch.game_id  = "GVFJ08";
    ModPatchWriteOp op{};
    op.addr    = kAspectMainVa;
    op.type    = ModPatchValueType::F32Be;
    op.f32_val = kAspect16x9;
    good_patch.writes.push_back(op);

    const ModPatchApplyResult patch_res = adapter.apply_hotpatch_bundle(good_patch);
    check_true(patch_res.status == ModPatchStatus::Ok && patch_res.writes_applied == 1u, "hotpatch applied");
    check_near(mem.read_f32(kAspectMainVa), kAspect16x9, 1e-5f, "MEM1 0x801F6880 patched to 16:9");
    check_true(adapter.hotpatch_engine().is_patch_applied("widescreen_16x9_aspect"), "patch recorded active");

    // Attempt out-of-bounds patch into .text (0x80003100) -> must be rejected
    ModPatchBundle oob_patch{};
    oob_patch.patch_id = "illegal_text_patch";
    oob_patch.game_id  = "GVFJ08";
    ModPatchWriteOp oob_op{};
    oob_op.addr    = 0x80003100u;
    oob_op.type    = ModPatchValueType::U32Be;
    oob_op.u32_val = 0x60000000u;
    oob_patch.writes.push_back(oob_op);
    const ModPatchApplyResult oob_res = adapter.apply_hotpatch_bundle(oob_patch);
    check_true(oob_res.status == ModPatchStatus::OutOfBoundsRegion, "out-of-bounds .text patch rejected");

    // ---- 4. Unified Frame Stepping & Watchdog Heartbeat ----
    const HostAdapterFrameReport f1 = adapter.step_frame(1ull, 0x01u, 16.6667);
    check_true(f1.ok && f1.heartbeat_recorded && f1.frame_index == 1ull, "frame 1 stepped & heartbeat recorded");
    check_true(step_cb_calls == 1u, "frame step callback invoked");
    check_true(!adapter.step_watchdog_ms(200ull), "watchdog does not trip at 200ms");

    const HostAdapterFrameReport f2 = adapter.step_frame(2ull, 0x02u, 16.6667);
    check_true(f2.ok && f2.heartbeat_recorded && f2.frame_index == 2ull, "frame 2 stepped & resets stall timer");
    check_true(!adapter.step_watchdog_ms(350ull), "watchdog timer reset by frame 2 heartbeat");

    // Pause freezes watchdog
    check_true(adapter.pause() && adapter.supervisor().is_paused(), "paused cleanly");
    check_true(!adapter.step_watchdog_ms(1000ull), "watchdog frozen while paused");
    check_true(!adapter.step_frame(3ull, 0u).ok, "frame step rejected while paused");

    // Resume resets stall timer and trigger stalled-frame watchdog trip past 500ms
    check_true(adapter.resume() && adapter.supervisor().is_running(), "resumed cleanly");
    check_true(adapter.step_watchdog_ms(550ull), "watchdog trips after exceeding 500ms total stall");
    check_true(adapter.supervisor().is_watchdog_tripped(), "supervisor marks watchdog tripped");
    check_true(watchdog_cb_calls == 1u && last_wd_stalled >= 500ull, "watchdog callback fired with stall duration");

    // ---- 5. Reset Rolls Back Patches & Restores Running State ----
    std::string reset_msg;
    check_true(adapter.reset(reset_msg) && reset_cb_calls == 1u, "reset succeeded");
    check_near(mem.read_f32(kAspectMainVa), kAspect4x3, 1e-5f, "reset rolled back MEM1 aspect to 4:3");
    check_true(adapter.supervisor().is_running(), "supervisor Running after reset");

    // Re-apply hotpatch before shutdown to verify ordered shutdown rollback
    check_true(adapter.apply_hotpatch_bundle(good_patch).status == ModPatchStatus::Ok, "re-apply hotpatch before shutdown");
    check_near(mem.read_f32(kAspectMainVa), kAspect16x9, 1e-5f, "MEM1 patched again before shutdown");

    // ---- 6. Deterministic Ordered Shutdown ----
    check_true(adapter.shutdown(), "shutdown succeeded");
    check_true(adapter.supervisor().state() == HostLifeState::Shutdown, "supervisor state == Shutdown");
    check_true(shutdown_cb_calls == 1u, "on_shutdown callback invoked");
    check_near(mem.read_f32(kAspectMainVa), kAspect4x3, 1e-5f, "ordered shutdown rolled back hotpatch to 4:3");

    const auto& order = adapter.supervisor().executed_shutdown_order();
    check_true(order.size() == 4u && order[0] == "hotpatch_rollback" && order[1] == "vfs_reset" &&
               order[2] == "coordinator_reset" && order[3] == "host_teardown",
               "shutdown stages executed in deterministic priority order");

    const HostAdapterSnapshot snap = adapter.snapshot();
    check_true(snap.frames_completed == 2ull && snap.watchdog_trips == 1ull &&
               snap.rolled_back_on_close == 1u && snap.applied_hotpatches == 0u,
               "final snapshot counters accurate");
    check_true(!adapter.export_diagnostics_json().empty(), "diagnostics JSON exported");

    std::cout << "test_host_coordinator_adapter: PASS=" << g_pass << " FAIL=" << g_fail << "\n";
    return (g_fail == 0) ? 0 : 1;
}
