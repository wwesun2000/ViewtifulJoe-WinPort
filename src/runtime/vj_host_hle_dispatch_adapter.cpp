#include "runtime/vj_host_hle_dispatch_adapter.hpp"

#include <bit>
#include <limits>

namespace vj::runtime {

namespace {

uint32_t card_capacity_to_device_id(CardBrokerCapacity cap) noexcept {
    switch (cap) {
        case CardBrokerCapacity::Blocks59:
            return 0x00000004u;
        case CardBrokerCapacity::Blocks251:
            return 0x00000010u;
        case CardBrokerCapacity::Blocks1019:
            return 0x00000040u;
    }
    return 0x00000004u;
}

} // namespace

VjHostHleDispatchAdapter::VjHostHleDispatchAdapter() {
    reset();
}

void VjHostHleDispatchAdapter::reset() {
    scheduler_.reset();
    exi_.reset();
    si_pad_.reset();
    card_.reset();
    mmu_.reset();
    exceptions_.reset();
    boot_cfg_ = HleDispatchBootConfig{};
    frames_ticked_ = 0ull;
}

bool VjHostHleDispatchAdapter::configure_boot(const HleDispatchBootConfig& cfg) {
    reset();
    boot_cfg_ = cfg;
    if (boot_cfg_.ticks_per_frame == 0ull) {
        boot_cfg_.ticks_per_frame = kOsSchedTicksPerViRetrace;
    }

    // 1. Configure MEM1 arena bounds & Locked-L1 state.
    if (!mmu_.os_set_mem1_arena_hi(cfg.arena_hi)) {
        return false;
    }
    if (!mmu_.os_set_mem1_arena_lo(cfg.arena_lo)) {
        return false;
    }
    mmu_.set_locked_l1_enabled(cfg.enable_locked_l1);

    // 2. Configure EXI RTC epoch & 64-byte Boot SRAM settings.
    exi_.set_rtc_seconds(cfg.initial_rtc_seconds);
    exi_.set_sram_counter_bias(cfg.sram_counter_bias);
    exi_.set_sram_progressive_scan(cfg.progressive_scan);
    exi_.set_sram_eurgb60(cfg.eurgb60);
    exi_.set_sram_sound_mode(cfg.sound_mode);
    exi_.set_sram_display_offset_h(cfg.display_offset_h);
    exi_.set_sram_language(cfg.language);
    (void)exi_.validate_and_repair_sram_checksum();

    // 3. Configure dual-slot Memory Card broker and mirror attachment to EXI bus.
    card_.set_hotswap_cooldown_frames(cfg.card_hotswap_cooldown_frames);
    if (cfg.mount_slot_a) {
        if (card_.mount_slot(0u, cfg.slot_a_capacity) != CardBrokerStatus::Ready) {
            return false;
        }
    }
    if (cfg.mount_slot_b) {
        if (card_.mount_slot(1u, cfg.slot_b_capacity) != CardBrokerStatus::Ready) {
            return false;
        }
    }
    sync_card_exi_presence();

    // 4. Configure default SI Port 0 connection and origin calibration.
    if (cfg.connect_port0) {
        (void)si_pad_.connect_port(0u);
        (void)si_pad_.calibrate_origin(0u);
    }

    return true;
}

HleDispatchFrameResult VjHostHleDispatchAdapter::tick_frame(const HleDispatchFrameInput& input) {
    HleDispatchFrameResult result{};
    const uint64_t dt = (input.delta_ticks > 0ull) ? input.delta_ticks : boot_cfg_.ticks_per_frame;

    // 1. Advance OS thread scheduler at VI retrace boundary & fire due alarms.
    result.alarms_fired = scheduler_.on_vi_retrace(dt);
    result.current_tick = scheduler_.current_tick();
    result.active_thread_id = scheduler_.os_get_current_thread();

    // 2. Advance EXI RTC timebase ticks & optionally validate/repair SRAM checksum.
    exi_.advance_timebase_ticks(dt);
    if (input.validate_sram) {
        result.sram_repaired = exi_.validate_and_repair_sram_checksum();
    }
    result.effective_rtc_seconds = exi_.effective_rtc_seconds();

    // 3. Feed SI 4-port raw inputs, poll all ports, step rumble motors.
    for (uint8_t port = 0u; port < kSiPadCtrlPortCount; ++port) {
        if (input.has_raw_input[port]) {
            (void)si_pad_.set_raw_input(port, input.raw_inputs[port]);
        }
    }
    result.pads_polled = static_cast<uint8_t>(std::popcount(si_pad_.poll_all()));
    si_pad_.step_all_motors();

    // 4. Mirror Port 0 button edge state into MEM1 if requested and MMU-valid.
    if (input.mirror_port0_to_mem1 && !input.mem1_buffer.empty()) {
        if (input.port0_mem1_offset <= static_cast<size_t>(kMemGuardMem1Size) &&
            input.port0_mem1_offset <= static_cast<size_t>(std::numeric_limits<uint32_t>::max())) {
            const uint32_t mirror_va =
                kMemGuardCachedBase + static_cast<uint32_t>(input.port0_mem1_offset);
            if (mmu_.validate_access(
                    mirror_va,
                    static_cast<uint32_t>(kSiPadCtrlPort0MirrorSize),
                    MemGuardAccessKind::Write,
                    result.active_thread_id)) {
                result.port0_mem1_mirrored =
                    si_pad_.mirror_edges_to_mem1(0u, input.mem1_buffer, input.port0_mem1_offset);
            }
        }
    }

    // 5. Advance Memory Card Slot A/B hot-swap cooldown timers & sync EXI presence.
    card_.step_frame();
    sync_card_exi_presence();

    const CardBrokerSlotSnapshot snap_a = card_.slot_snapshot(0u);
    const CardBrokerSlotSnapshot snap_b = card_.slot_snapshot(1u);
    result.slot_a_mounted = snap_a.mounted;
    result.slot_b_mounted = snap_b.mounted;
    result.slot_a_cooldown = snap_a.cooldown_frames;
    result.slot_b_cooldown = snap_b.cooldown_frames;

    ++frames_ticked_;
    result.frame_index = frames_ticked_;
    result.mmu_faults_total = mmu_.stats().faults_recorded;
    result.exceptions_total = total_exception_dispatches();
    return result;
}

bool VjHostHleDispatchAdapter::validate_and_dispatch_mmu_fault(
    uint32_t vaddr,
    uint32_t access_size,
    MemGuardAccessKind access_kind,
    PPCContext& ctx,
    uint32_t context_tag,
    OsExcDispatchResult* out_exc
) {
    if (mmu_.validate_access(vaddr, access_size, access_kind, context_tag)) {
        return true;
    }

    OsExcEvent ev{};
    ev.vector_id = OsExcVector::Dsi;
    ev.fault_pc = ctx.pc;
    ev.dsisr = (access_kind == MemGuardAccessKind::Write) ? 0x02000000u : 0x40000000u;
    ev.dar = vaddr;

    const OsExcDispatchResult disp = exceptions_.dispatch(ev, ctx);
    if (out_exc != nullptr) {
        *out_exc = disp;
    }
    return false;
}

bool VjHostHleDispatchAdapter::check_stack_and_dispatch(
    uint32_t thread_tag,
    uint32_t sp_va,
    uint32_t observed_canary,
    PPCContext& ctx,
    OsExcDispatchResult* out_exc
) {
    if (mmu_.check_stack_pointer(thread_tag, sp_va, observed_canary)) {
        return true;
    }

    OsExcEvent ev{};
    ev.vector_id = OsExcVector::Dsi;
    ev.fault_pc = ctx.pc;
    ev.dsisr = 0x02000000u;
    ev.dar = sp_va;

    const OsExcDispatchResult disp = exceptions_.dispatch(ev, ctx);
    if (out_exc != nullptr) {
        *out_exc = disp;
    }
    return false;
}

CardBrokerStatus VjHostHleDispatchAdapter::hotswap_card_slot(
    uint8_t slot,
    CardBrokerCapacity new_cap
) {
    const CardBrokerStatus st = card_.hotswap_slot(slot, new_cap);
    sync_card_exi_presence();
    return st;
}

bool VjHostHleDispatchAdapter::save_context_be(
    const PPCContext& ctx,
    std::span<uint8_t> dst_be,
    OsExcMeta meta
) const noexcept {
    return VjOsExceptionContext::save_os_context(ctx, dst_be, meta);
}

bool VjHostHleDispatchAdapter::load_context_be(
    std::span<const uint8_t> src_be,
    PPCContext& ctx,
    OsExcMeta* out_meta
) const noexcept {
    return VjOsExceptionContext::load_os_context(src_be, ctx, out_meta);
}

HleDispatchSnapshot VjHostHleDispatchAdapter::snapshot() const noexcept {
    HleDispatchSnapshot snap{};
    snap.frames_ticked = frames_ticked_;
    snap.scheduler = scheduler_.stats();
    snap.exi = exi_.stats();
    snap.sram_flags = exi_.read_sram_boot_flags();
    for (uint8_t p = 0u; p < kSiPadCtrlPortCount; ++p) {
        snap.pad_ports[p] = si_pad_.port_snapshot(p);
    }
    snap.slot_a = card_.slot_snapshot(0u);
    snap.slot_b = card_.slot_snapshot(1u);
    snap.mmu = mmu_.stats();
    snap.exception_dsi_count = exceptions_.dispatch_count(OsExcVector::Dsi);
    snap.exception_decrementer_cnt = exceptions_.dispatch_count(OsExcVector::Decrementer);
    snap.exception_total_count = total_exception_dispatches();
    return snap;
}

void VjHostHleDispatchAdapter::sync_card_exi_presence() noexcept {
    for (uint8_t slot = 0u; slot < kCardBrokerSlotCount; ++slot) {
        const CardBrokerSlotSnapshot s = card_.slot_snapshot(slot);
        exi_.set_memcard_attached(slot, s.mounted, card_capacity_to_device_id(s.geometry.capacity));
    }
}

uint64_t VjHostHleDispatchAdapter::total_exception_dispatches() const noexcept {
    uint64_t sum = 0ull;
    for (size_t i = 0u; i < kOsExcVectorCount; ++i) {
        sum += exceptions_.dispatch_count(static_cast<OsExcVector>(i));
    }
    return sum;
}

} // namespace vj::runtime
