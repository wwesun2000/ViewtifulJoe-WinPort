#include "decompiled/vj_lift_game_pad_rumble_hooks.hpp"

#include <array>

namespace vj::decompiled {

namespace {

int32_t trampoline_pad_init(void* user_ctx, uint32_t arg0, uint32_t /*arg1*/) noexcept {
    auto* ctx = static_cast<LiftPadDispatchCtx*>(user_ctx);
    if (!ctx || !ctx->lifter || !ctx->memory) {
        return -1;
    }
    const uint32_t connect_mask = (arg0 == 0u) ? 0x01u : (arg0 & 0x0Fu);
    return ctx->lifter->lift_pad_init(*ctx->memory, connect_mask) ? 0 : -2;
}

int32_t trampoline_pad_poll(void* user_ctx, uint32_t /*arg0*/, uint32_t /*arg1*/) noexcept {
    auto* ctx = static_cast<LiftPadDispatchCtx*>(user_ctx);
    if (!ctx || !ctx->lifter || !ctx->memory) {
        return -1;
    }
    return ctx->lifter->lift_pad_poll_and_process(*ctx->memory) ? 0 : -2;
}

int32_t trampoline_pad_rumble(void* user_ctx, uint32_t /*arg0*/, uint32_t /*arg1*/) noexcept {
    auto* ctx = static_cast<LiftPadDispatchCtx*>(user_ctx);
    if (!ctx || !ctx->lifter || !ctx->memory) {
        return -1;
    }
    return ctx->lifter->lift_pad_rumble_update(*ctx->memory) ? 0 : -2;
}

} // namespace

bool VjLiftGamePadRumbleHooks::lift_pad_init(vj::runtime::Memory& mem, uint32_t connect_mask) {
    using namespace pad_rumble_anchors;
    controller_.reset();

    bool ok = true;
    ok = mem.zero_range(kAddrRawPadStatusArray,
                        static_cast<size_t>(vj::runtime::kSiPadCtrlPortCount) * kRawPadStatusStride) && ok;
    ok = mem.zero_range(kAddrStagingPadArray,
                        static_cast<size_t>(vj::runtime::kSiPadCtrlPortCount) * kStagingPadStride) && ok;
    ok = mem.zero_range(kAddrGamePadArray,
                        static_cast<size_t>(vj::runtime::kSiPadCtrlPortCount) * kGamePadStride) && ok;

    for (uint8_t port = 0u; port < vj::runtime::kSiPadCtrlPortCount; ++port) {
        if ((connect_mask & (1u << port)) != 0u) {
            (void)controller_.connect_port(port);
            (void)controller_.calibrate_origin(port);
        }
        ok = sync_port_to_mem1(mem, port) && ok;
    }

    if (ok) {
        ++stats_.init_calls;
    }
    return ok;
}

bool VjLiftGamePadRumbleHooks::lift_pad_poll_and_process(vj::runtime::Memory& mem) {
    (void)controller_.poll_all();

    bool ok = true;
    for (uint8_t port = 0u; port < vj::runtime::kSiPadCtrlPortCount; ++port) {
        ok = sync_port_to_mem1(mem, port) && ok;
    }
    if (ok) {
        ++stats_.poll_calls;
    }
    return ok;
}

bool VjLiftGamePadRumbleHooks::lift_pad_rumble_update(vj::runtime::Memory& mem) {
    controller_.step_all_motors();

    bool ok = true;
    for (uint8_t port = 0u; port < vj::runtime::kSiPadCtrlPortCount; ++port) {
        ok = sync_motor_to_mem1(mem, port) && ok;
    }
    if (ok) {
        ++stats_.rumble_update_calls;
    }
    return ok;
}

bool VjLiftGamePadRumbleHooks::request_rumble(
    uint8_t port,
    vj::runtime::SiPadCtrlMotorCmd cmd,
    uint16_t duration_frames,
    bool immediate
) {
    if (port >= vj::runtime::kSiPadCtrlPortCount) {
        return false;
    }
    if (immediate) {
        return controller_.control_motor_immediate(port, cmd, duration_frames);
    }
    return controller_.enqueue_motor_command(port, cmd, duration_frames);
}

bool VjLiftGamePadRumbleHooks::sync_port_to_mem1(vj::runtime::Memory& mem, uint8_t port) {
    using namespace pad_rumble_anchors;
    if (port >= vj::runtime::kSiPadCtrlPortCount) {
        return false;
    }

    const vj::runtime::SiPadCtrlPortSnapshot snap = controller_.port_snapshot(port);

    // 1. Write 12-byte raw big-endian PADStatus at 0x802C6EF4 + port * 12
    const auto raw_be = vj::runtime::VjSiPadController::serialize_status_be(snap.raw_status);
    bool ok = mem.write_bytes(raw_pad_slot_addr(port), raw_be.data(), raw_be.size());

    // 2. Write clamped PADStatus + edge state into staging array at 0x8026FA80 + port * 60
    const uint32_t stage_va = staging_pad_slot_addr(port);
    const auto clamped_be = vj::runtime::VjSiPadController::serialize_status_be(snap.clamped_status);
    ok = mem.write_bytes(stage_va, clamped_be.data(), clamped_be.size()) && ok;
    ok = mem.write_u32(stage_va + 0x10u, snap.edges.held) && ok;
    ok = mem.write_u32(stage_va + 0x14u, snap.edges.trig) && ok;
    ok = mem.write_u32(stage_va + 0x18u, snap.edges.release) && ok;
    ok = mem.write_u32(stage_va + 0x1Cu, snap.edges.repeat) && ok;

    // 3. Write game_pad_array slot at 0x8026F7A0 + port * 0xB8
    // Port 0 edges land at exact verified addresses 0x8026F7B4..0x8026F7C0.
    const uint32_t slot_va = game_pad_slot_addr(port);
    ok = mem.write_u32(slot_va + kSlotOffConnectedFlag, snap.connected ? 1u : 0u) && ok;
    ok = mem.write_u8(slot_va + kSlotOffStickX, static_cast<uint8_t>(snap.clamped_status.stick_x)) && ok;
    ok = mem.write_u8(slot_va + kSlotOffStickY, static_cast<uint8_t>(snap.clamped_status.stick_y)) && ok;
    ok = mem.write_u8(slot_va + kSlotOffSubstickX, static_cast<uint8_t>(snap.clamped_status.substick_x)) && ok;
    ok = mem.write_u8(slot_va + kSlotOffSubstickY, static_cast<uint8_t>(snap.clamped_status.substick_y)) && ok;
    ok = mem.write_u8(slot_va + kSlotOffTriggerL, snap.clamped_status.trigger_left) && ok;
    ok = mem.write_u8(slot_va + kSlotOffTriggerR, snap.clamped_status.trigger_right) && ok;
    ok = mem.write_u8(slot_va + kSlotOffErrCode, static_cast<uint8_t>(static_cast<int8_t>(snap.clamped_status.err))) && ok;

    std::array<uint8_t, vj::runtime::kSiPadCtrlPort0MirrorSize> edge_be{};
    if (controller_.mirror_edges_be(port, edge_be)) {
        ok = mem.write_bytes(slot_va + kSlotOffHeld, edge_be.data(), edge_be.size()) && ok;
    } else {
        ok = mem.write_u32(slot_va + kSlotOffHeld, snap.edges.held) && ok;
        ok = mem.write_u32(slot_va + kSlotOffTrig, snap.edges.trig) && ok;
        ok = mem.write_u32(slot_va + kSlotOffRelease, snap.edges.release) && ok;
        ok = mem.write_u32(slot_va + kSlotOffRepeat, snap.edges.repeat) && ok;
    }

    ok = sync_motor_to_mem1(mem, port) && ok;
    if (ok) {
        ++stats_.mem1_sync_writes;
    }
    return ok;
}

bool VjLiftGamePadRumbleHooks::sync_motor_to_mem1(vj::runtime::Memory& mem, uint8_t port) {
    using namespace pad_rumble_anchors;
    if (port >= vj::runtime::kSiPadCtrlPortCount) {
        return false;
    }
    const vj::runtime::SiPadCtrlPortSnapshot snap = controller_.port_snapshot(port);
    const uint32_t slot_va = game_pad_slot_addr(port);

    bool ok = true;
    ok = mem.write_u32(slot_va + kSlotOffRumbleCmd, static_cast<uint32_t>(snap.motor.active_command)) && ok;
    ok = mem.write_u32(slot_va + kSlotOffRumbleRemaining, static_cast<uint32_t>(snap.motor.remaining_frames)) && ok;
    ok = mem.write_f32(slot_va + kSlotOffRumbleIntensity, snap.motor.intensity) && ok;
    return ok;
}

bool VjLiftGamePadRumbleHooks::register_hooks(
    DecompDispatchRegistry& registry,
    bool allow_override
) {
    using namespace pad_rumble_anchors;
    const DispatchRegisterStatus s1 = registry.register_handler(
        kFnPadInitWrapper, "lift_pad_init_wrapper", &trampoline_pad_init, allow_override);
    const DispatchRegisterStatus s2 = registry.register_handler(
        kFnPadPollAndProcess, "lift_pad_poll_and_process", &trampoline_pad_poll, allow_override);
    const DispatchRegisterStatus s3 = registry.register_handler(
        kFnPadRumbleUpdate, "lift_pad_rumble_update", &trampoline_pad_rumble, allow_override);

    return s1 == DispatchRegisterStatus::Ok &&
           s2 == DispatchRegisterStatus::Ok &&
           s3 == DispatchRegisterStatus::Ok;
}

} // namespace vj::decompiled
