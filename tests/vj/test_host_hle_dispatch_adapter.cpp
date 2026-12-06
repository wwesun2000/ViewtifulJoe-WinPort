#include "runtime/vj_host_hle_dispatch_adapter.hpp"

#include <array>
#include <cstdint>
#include <iostream>
#include <vector>

namespace {

int g_pass_count = 0;
int g_fail_count = 0;

void check_impl(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_pass_count;
    } else {
        ++g_fail_count;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check_impl(static_cast<bool>(expr), #expr, __LINE__)

uint32_t read_be32(const uint8_t* ptr) noexcept {
    return (static_cast<uint32_t>(ptr[0]) << 24u) |
           (static_cast<uint32_t>(ptr[1]) << 16u) |
           (static_cast<uint32_t>(ptr[2]) << 8u)  |
           static_cast<uint32_t>(ptr[3]);
}

} // namespace

int main() {
    using namespace vj::runtime;

    VjHostHleDispatchAdapter adapter;

    // 1. Configure boot state across MMU, EXI/SRAM, CARD Slot A/B, and SI Port 0
    HleDispatchBootConfig boot{};
    boot.arena_lo = kMemGuardCachedBase + 0x00400000u;
    boot.arena_hi = kMemGuardCachedBase + 0x01700000u;
    boot.initial_rtc_seconds = 100000u;
    boot.sram_counter_bias = -120;
    boot.progressive_scan = true;
    boot.eurgb60 = true;
    boot.sound_mode = VjExiSoundMode::DolbyProLogicII;
    boot.display_offset_h = 4;
    boot.language = VjExiSramLanguage::English;
    boot.mount_slot_a = true;
    boot.slot_a_capacity = CardBrokerCapacity::Blocks59;
    boot.mount_slot_b = true;
    boot.slot_b_capacity = CardBrokerCapacity::Blocks251;
    boot.card_hotswap_cooldown_frames = 3u;
    boot.connect_port0 = true;
    boot.enable_locked_l1 = true;

    VJ_CHECK(adapter.configure_boot(boot));
    VJ_CHECK(adapter.mmu_guard().os_get_mem1_arena_lo() == boot.arena_lo);
    VJ_CHECK(adapter.mmu_guard().os_get_mem1_arena_hi() == boot.arena_hi);
    VJ_CHECK(adapter.mmu_guard().is_locked_l1_enabled());

    // 2. Verify SRAM boot settings and checksum validity
    const VjExiSramBootFlags sram_flags = adapter.exi_bus().read_sram_boot_flags();
    VJ_CHECK(sram_flags.progressive_scan);
    VJ_CHECK(sram_flags.eurgb60);
    VJ_CHECK(sram_flags.sound_mode == VjExiSoundMode::DolbyProLogicII);
    VJ_CHECK(sram_flags.display_offset_h == 4);
    VJ_CHECK(sram_flags.language == VjExiSramLanguage::English);
    VJ_CHECK(sram_flags.counter_bias == -120);
    VJ_CHECK(sram_flags.checksum_valid);
    VJ_CHECK(adapter.exi_bus().effective_rtc_seconds() == 99880ll);

    // 3. Register OS threads + alarm and verify synchronized VI retrace tick
    VJ_CHECK(adapter.scheduler().os_create_thread(10u, 0x1000u, 0u, kMemGuardCachedBase + 0x00500000u, 4096u, 16, false, "main"));
    VJ_CHECK(adapter.scheduler().os_create_thread(20u, 0x2000u, 0u, kMemGuardCachedBase + 0x00510000u, 4096u, 8, false, "audio"));
    VJ_CHECK(adapter.scheduler().os_resume_thread(10u) == 1);
    VJ_CHECK(adapter.scheduler().os_get_current_thread() == 10u);
    VJ_CHECK(adapter.scheduler().os_resume_thread(20u) == 1);
    VJ_CHECK(adapter.scheduler().os_get_current_thread() == 20u);

    uint32_t alarm_hits = 0u;
    VJ_CHECK(adapter.scheduler().os_create_alarm(1u));
    VJ_CHECK(adapter.scheduler().os_set_alarm(
        1u,
        kOsSchedTicksPerViRetrace,
        [&alarm_hits](uint32_t, uint64_t, uint32_t) { ++alarm_hits; },
        0x77u
    ));

    // 4. Connect all 4 SI ports and tick a frame with Port 0 MEM1 edge mirroring
    VJ_CHECK(adapter.si_pad().connect_port(1u));
    VJ_CHECK(adapter.si_pad().connect_port(2u));
    VJ_CHECK(adapter.si_pad().connect_port(3u));
    adapter.si_pad().calibrate_all_origins();

    std::vector<uint8_t> mem1(0x10000u, uint8_t{0});
    constexpr size_t kPort0Offset = 0x0400u;

    HleDispatchFrameInput f1{};
    f1.has_raw_input[0] = true;
    f1.raw_inputs[0].buttons = 0x0101u; // A + D-pad Left
    f1.raw_inputs[0].stick_x = 180u;
    f1.raw_inputs[0].stick_y = 128u;
    f1.has_raw_input[1] = true;
    f1.raw_inputs[1].buttons = 0x0200u;
    f1.mem1_buffer = std::span<uint8_t>(mem1);
    f1.port0_mem1_offset = kPort0Offset;
    f1.mirror_port0_to_mem1 = true;

    const HleDispatchFrameResult r1 = adapter.tick_frame(f1);
    VJ_CHECK(r1.frame_index == 1ull);
    VJ_CHECK(r1.current_tick == kOsSchedTicksPerViRetrace);
    VJ_CHECK(r1.alarms_fired == 1u);
    VJ_CHECK(alarm_hits == 1u);
    VJ_CHECK(r1.active_thread_id == 20u);
    VJ_CHECK(r1.pads_polled == 4u);
    VJ_CHECK(r1.port0_mem1_mirrored);
    VJ_CHECK(!r1.sram_repaired);
    VJ_CHECK(r1.slot_a_mounted);
    VJ_CHECK(r1.slot_b_mounted);
    VJ_CHECK(read_be32(mem1.data() + kPort0Offset) == 0x00000101u);      // held
    VJ_CHECK(read_be32(mem1.data() + kPort0Offset + 4u) == 0x00000101u); // trig

    // 5. Corrupt SRAM byte and confirm next frame auto-repairs checksum
    adapter.exi_bus().sram_raw_mutable()[0x08u] ^= 0xFFu;
    VJ_CHECK(!VjExiRtcSramBus::verify_sram_checksum(adapter.exi_bus().sram_raw()));

    // Trigger Slot A hot-swap with 3-frame cooldown and verify countdown across ticks
    const CardBrokerStatus swap_st = adapter.hotswap_card_slot(0u, CardBrokerCapacity::Blocks1019);
    VJ_CHECK(swap_st == CardBrokerStatus::Ready || swap_st == CardBrokerStatus::Busy);
    const HleDispatchFrameResult r2 = adapter.tick_frame(HleDispatchFrameInput{});
    VJ_CHECK(r2.frame_index == 2ull);
    VJ_CHECK(r2.sram_repaired);
    VJ_CHECK(VjExiRtcSramBus::verify_sram_checksum(adapter.exi_bus().sram_raw()));
    VJ_CHECK(r2.slot_a_cooldown == 2u);

    const HleDispatchFrameResult r3 = adapter.tick_frame(HleDispatchFrameInput{});
    const HleDispatchFrameResult r4 = adapter.tick_frame(HleDispatchFrameInput{});
    VJ_CHECK(r3.slot_a_cooldown == 1u);
    VJ_CHECK(r4.slot_a_cooldown == 0u);
    VJ_CHECK(r4.slot_a_mounted);
    VJ_CHECK(adapter.card_broker().slot_snapshot(0u).geometry.capacity == CardBrokerCapacity::Blocks1019);

    // 6. Verify MMU bounds validation + DSI exception dispatch & stack guard check
    uint32_t dsi_hits = 0u;
    VJ_CHECK(adapter.exception_context().set_handler(
        OsExcVector::Dsi,
        [&dsi_hits](const OsExcEvent& ev, PPCContext&) {
            ++dsi_hits;
            return ev.vector_id == OsExcVector::Dsi;
        }
    ));

    PPCContext ppc{};
    ppc.pc = kMemGuardCachedBase + 0x00010000u;
    ppc.r[1] = kMemGuardCachedBase + 0x00500F00u;

    // Valid MEM1 cached access succeeds without dispatching DSI
    VJ_CHECK(adapter.validate_and_dispatch_mmu_fault(
        kMemGuardCachedBase + 0x00100000u, 32u, MemGuardAccessKind::Read, ppc, 20u
    ));
    VJ_CHECK(dsi_hits == 0u);

    // Out-of-range unmapped access records fault and dispatches DSI
    OsExcDispatchResult exc_res{};
    VJ_CHECK(!adapter.validate_and_dispatch_mmu_fault(
        0x12340000u, 4u, MemGuardAccessKind::Write, ppc, 20u, &exc_res
    ));
    VJ_CHECK(exc_res.handled);
    VJ_CHECK(dsi_hits == 1u);

    // Stack guard violation dispatches DSI
    VJ_CHECK(adapter.mmu_guard().register_stack_guard(
        20u,
        kMemGuardCachedBase + 0x00510000u,
        kMemGuardCachedBase + 0x00511000u,
        256u
    ));
    VJ_CHECK(adapter.check_stack_and_dispatch(
        20u, kMemGuardCachedBase + 0x00510800u, kMemGuardDefaultCanary, ppc
    ));
    VJ_CHECK(!adapter.check_stack_and_dispatch(
        20u, kMemGuardCachedBase + 0x00510040u, kMemGuardDefaultCanary, ppc, &exc_res
    ));
    VJ_CHECK(dsi_hits == 2u);

    // 7. Verify 776B big-endian OSContext save/restore round-trip & snapshot telemetry
    std::array<uint8_t, kOsExcContextBytes> ctx_buf{};
    VJ_CHECK(adapter.save_context_be(ppc, ctx_buf));
    PPCContext restored{};
    VJ_CHECK(adapter.load_context_be(ctx_buf, restored));
    VJ_CHECK(restored.srr0 == ppc.pc);
    VJ_CHECK(restored.r[1] == ppc.r[1]);

    const HleDispatchSnapshot snap = adapter.snapshot();
    VJ_CHECK(snap.frames_ticked == 4ull);
    VJ_CHECK(snap.exception_dsi_count == 2ull);
    VJ_CHECK(snap.exception_total_count == 2ull);
    VJ_CHECK(snap.mmu.faults_recorded >= 2ull);

    std::cout << "test_host_hle_dispatch_adapter: " << g_pass_count
              << " passed, " << g_fail_count << " failed.\n";
    return (g_fail_count == 0) ? 0 : 1;
}
