#include "vj_recomp_v9_master_dispatch.hpp"

#include <algorithm>

namespace vj::decompiled {

namespace {

template <VjV9RecompSliceKind Slice, uint32_t Va>
void dispatch_stub_handler(VjV9MasterDispatchContext& ctx) noexcept {
    ctx.last_dispatched_va = Va;
    ctx.last_slice = Slice;
    ++ctx.total_dispatches;
    ++ctx.frame_ticks;
}

} // namespace

const std::array<VjV9MasterDispatchEntry, kVjV9MasterRegistryCount>& VjV9MasterDispatchRegistry::table() noexcept {
    // Strictly ascending verified GVFJ08 Rev 0 .text addresses from re_data/re_anchors_phase4_gameplay.json
    static constexpr std::array<VjV9MasterDispatchEntry, kVjV9MasterRegistryCount> kTable{{
        {0x80003E6Cu, VjV9RecompSliceKind::GxMtxLighting,   "C_MTXPerspective",           &dispatch_stub_handler<VjV9RecompSliceKind::GxMtxLighting,   0x80003E6Cu>},
        {0x8000B480u, VjV9RecompSliceKind::AxDvdStream,     "dvd_aram_worker_poll",       &dispatch_stub_handler<VjV9RecompSliceKind::AxDvdStream,     0x8000B480u>},
        {0x800E1D58u, VjV9RecompSliceKind::StageVfxCam,     "main_loop_entry",            &dispatch_stub_handler<VjV9RecompSliceKind::StageVfxCam,     0x800E1D58u>},
        {0x800E24ACu, VjV9RecompSliceKind::GxMtxLighting,   "viewport_and_xfb_commit",    &dispatch_stub_handler<VjV9RecompSliceKind::GxMtxLighting,   0x800E24ACu>},
        {0x800E272Cu, VjV9RecompSliceKind::GxMtxLighting,   "gx_frame_begin",             &dispatch_stub_handler<VjV9RecompSliceKind::GxMtxLighting,   0x800E272Cu>},
        {0x800E28E8u, VjV9RecompSliceKind::BossEnemyAi,     "scene_render_commit",        &dispatch_stub_handler<VjV9RecompSliceKind::BossEnemyAi,     0x800E28E8u>},
        {0x800E389Cu, VjV9RecompSliceKind::BossEnemyAi,     "fiber_scheduler_tick",       &dispatch_stub_handler<VjV9RecompSliceKind::BossEnemyAi,     0x800E389Cu>},
        {0x800E529Cu, VjV9RecompSliceKind::PadCardExi,      "disc_and_reset_gate",        &dispatch_stub_handler<VjV9RecompSliceKind::PadCardExi,      0x800E529Cu>},
        {0x800F944Cu, VjV9RecompSliceKind::PadCardExi,      "pad_poll_and_process",       &dispatch_stub_handler<VjV9RecompSliceKind::PadCardExi,      0x800F944Cu>},
        {0x80122FC0u, VjV9RecompSliceKind::AxDvdStream,     "audio_seq_tick",             &dispatch_stub_handler<VjV9RecompSliceKind::AxDvdStream,     0x80122FC0u>},
        {0x8019ED38u, VjV9RecompSliceKind::StageVfxCam,     "title_fsm_handler",          &dispatch_stub_handler<VjV9RecompSliceKind::StageVfxCam,     0x8019ED38u>},
        {0x801A5390u, VjV9RecompSliceKind::StageVfxCam,     "progressive_scan_fsm",       &dispatch_stub_handler<VjV9RecompSliceKind::StageVfxCam,     0x801A5390u>},
        {0x801A8D68u, VjV9RecompSliceKind::StageVfxCam,     "camera_fovy_update",         &dispatch_stub_handler<VjV9RecompSliceKind::StageVfxCam,     0x801A8D68u>},
        {0x801AA990u, VjV9RecompSliceKind::PlayerVWatchFsm, "vfx_dispatch_pass0",         &dispatch_stub_handler<VjV9RecompSliceKind::PlayerVWatchFsm, 0x801AA990u>},
        {0x801AAA30u, VjV9RecompSliceKind::PlayerVWatchFsm, "vfx_dispatch_pass1",         &dispatch_stub_handler<VjV9RecompSliceKind::PlayerVWatchFsm, 0x801AAA30u>},
        {0x801AAAD0u, VjV9RecompSliceKind::PlayerVWatchFsm, "vfx_dispatch_pass2",         &dispatch_stub_handler<VjV9RecompSliceKind::PlayerVWatchFsm, 0x801AAAD0u>}
    }};
    return kTable;
}

bool VjV9MasterDispatchRegistry::verify_registry_integrity() noexcept {
    const auto& t = table();
    uint32_t prev = 0u;
    for (size_t i = 0u; i < t.size(); ++i) {
        const uint32_t va = t[i].verified_guest_va;
        if (va < kVjV9TextRangeMin || va > kVjV9TextRangeMax) {
            return false;
        }
        if (i > 0u && va <= prev) {
            return false; // Duplicate or unsorted
        }
        if (t[i].handler == nullptr || t[i].symbol_name == nullptr || t[i].symbol_name[0] == '\0') {
            return false;
        }
        prev = va;
    }
    return true;
}

const VjV9MasterDispatchEntry* VjV9MasterDispatchRegistry::find_by_va(uint32_t guest_va) noexcept {
    if (guest_va < kVjV9TextRangeMin || guest_va > kVjV9TextRangeMax) {
        return nullptr;
    }
    const auto& t = table();
    const auto it = std::lower_bound(
        t.begin(),
        t.end(),
        guest_va,
        [](const VjV9MasterDispatchEntry& e, uint32_t va) noexcept {
            return e.verified_guest_va < va;
        }
    );
    if (it != t.end() && it->verified_guest_va == guest_va) {
        return &(*it);
    }
    return nullptr;
}

bool VjV9MasterDispatchRegistry::dispatch_va(uint32_t guest_va, VjV9MasterDispatchContext& ctx) noexcept {
    const auto* entry = find_by_va(guest_va);
    if (entry == nullptr || entry->handler == nullptr) {
        return false;
    }
    entry->handler(ctx);
    return true;
}

} // namespace vj::decompiled
