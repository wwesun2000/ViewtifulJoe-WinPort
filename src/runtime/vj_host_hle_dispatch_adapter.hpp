#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Unified Dolphin HLE Subsystems Dispatch Adapter
// Integrates VjOsThreadScheduler, VjExiRtcSramBus, VjSiPadController,
// VjCardMultislotBroker, VjMemArenaMmuGuard, and VjOsExceptionContext
// into a single deterministic per-frame HLE tick.
// Standalone C++20, zero <windows.h> dependency.
// ============================================================================

#include "runtime/vj_card_multislot_broker.hpp"
#include "runtime/vj_exi_rtc_sram_bus.hpp"
#include "runtime/vj_mem_arena_mmu_guard.hpp"
#include "runtime/vj_os_exception_context.hpp"
#include "runtime/vj_os_thread_scheduler.hpp"
#include "runtime/vj_si_pad_controller.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vj::runtime {

struct HleDispatchBootConfig {
    uint32_t           arena_lo                     = kMemGuardCachedBase + 0x00340000u;
    uint32_t           arena_hi                     = kMemGuardCachedBase + 0x017C0000u;
    uint32_t           initial_rtc_seconds          = 0u;
    int32_t            sram_counter_bias            = 0;
    bool               progressive_scan             = true;
    bool               eurgb60                      = false;
    VjExiSoundMode     sound_mode                   = VjExiSoundMode::Stereo;
    int8_t             display_offset_h             = 0;
    VjExiSramLanguage  language                     = VjExiSramLanguage::English;
    bool               mount_slot_a                 = true;
    CardBrokerCapacity slot_a_capacity              = CardBrokerCapacity::Blocks59;
    bool               mount_slot_b                 = false;
    CardBrokerCapacity slot_b_capacity              = CardBrokerCapacity::Blocks59;
    uint32_t           card_hotswap_cooldown_frames = 6u;
    uint64_t           ticks_per_frame              = kOsSchedTicksPerViRetrace;
    bool               connect_port0                = true;
    bool               enable_locked_l1             = false;
};

struct HleDispatchFrameInput {
    uint64_t                                          delta_ticks          = 0ull;
    std::array<bool, kSiPadCtrlPortCount>             has_raw_input{};
    std::array<SiPadCtrlRawInput, kSiPadCtrlPortCount> raw_inputs{};
    std::span<uint8_t>                                mem1_buffer{};
    size_t                                            port0_mem1_offset    = 0u;
    bool                                              mirror_port0_to_mem1 = false;
    bool                                              validate_sram        = true;
};

struct HleDispatchFrameResult {
    uint64_t frame_index           = 0ull;
    uint64_t current_tick          = 0ull;
    uint32_t alarms_fired          = 0u;
    uint32_t active_thread_id      = 0u;
    uint8_t  pads_polled           = 0u;
    bool     port0_mem1_mirrored   = false;
    bool     sram_repaired         = false;
    int64_t  effective_rtc_seconds = 0ll;
    bool     slot_a_mounted        = false;
    bool     slot_b_mounted        = false;
    uint32_t slot_a_cooldown       = 0u;
    uint32_t slot_b_cooldown       = 0u;
    uint64_t mmu_faults_total      = 0ull;
    uint64_t exceptions_total      = 0ull;
};

struct HleDispatchSnapshot {
    uint64_t                                               frames_ticked             = 0ull;
    OsSchedStats                                           scheduler{};
    VjExiBusStats                                          exi{};
    VjExiSramBootFlags                                     sram_flags{};
    std::array<SiPadCtrlPortSnapshot, kSiPadCtrlPortCount> pad_ports{};
    CardBrokerSlotSnapshot                                 slot_a{};
    CardBrokerSlotSnapshot                                 slot_b{};
    MemGuardStats                                          mmu{};
    uint64_t                                               exception_dsi_count       = 0ull;
    uint64_t                                               exception_decrementer_cnt = 0ull;
    uint64_t                                               exception_total_count     = 0ull;
};

class VjHostHleDispatchAdapter {
public:
    VjHostHleDispatchAdapter();

    void reset();
    bool configure_boot(const HleDispatchBootConfig& cfg);

    // Executes one synchronized 60 Hz HLE frame across OS scheduler, EXI/RTC/SRAM,
    // SI 4-port controller + MEM1 mirror, dual-slot CARD broker, and MMU guard.
    HleDispatchFrameResult tick_frame(const HleDispatchFrameInput& input);

    // Validates guest memory access through MMU guard; on fault dispatches DSI vector.
    bool validate_and_dispatch_mmu_fault(
        uint32_t vaddr,
        uint32_t access_size,
        MemGuardAccessKind access_kind,
        PPCContext& ctx,
        uint32_t context_tag = 0u,
        OsExcDispatchResult* out_exc = nullptr
    );

    // Checks thread stack guard sentinel; on violation dispatches DSI vector.
    bool check_stack_and_dispatch(
        uint32_t thread_tag,
        uint32_t sp_va,
        uint32_t observed_canary,
        PPCContext& ctx,
        OsExcDispatchResult* out_exc = nullptr
    );

    // Synchronizes a Memory Card hot-swap with the EXI bus attachment status.
    CardBrokerStatus hotswap_card_slot(uint8_t slot, CardBrokerCapacity new_cap);

    // Convenience wrappers around 776B big-endian OSContext save/restore.
    [[nodiscard]] bool save_context_be(
        const PPCContext& ctx,
        std::span<uint8_t> dst_be,
        OsExcMeta meta = OsExcMeta{0u, static_cast<uint16_t>(kOsExcStateFpSaved | kOsExcStateHasPs)}
    ) const noexcept;

    [[nodiscard]] bool load_context_be(
        std::span<const uint8_t> src_be,
        PPCContext& ctx,
        OsExcMeta* out_meta = nullptr
    ) const noexcept;

    // Direct subsystem accessors
    [[nodiscard]] VjOsThreadScheduler& scheduler() noexcept { return scheduler_; }
    [[nodiscard]] const VjOsThreadScheduler& scheduler() const noexcept { return scheduler_; }

    [[nodiscard]] VjExiRtcSramBus& exi_bus() noexcept { return exi_; }
    [[nodiscard]] const VjExiRtcSramBus& exi_bus() const noexcept { return exi_; }

    [[nodiscard]] VjSiPadController& si_pad() noexcept { return si_pad_; }
    [[nodiscard]] const VjSiPadController& si_pad() const noexcept { return si_pad_; }

    [[nodiscard]] VjCardMultislotBroker& card_broker() noexcept { return card_; }
    [[nodiscard]] const VjCardMultislotBroker& card_broker() const noexcept { return card_; }

    [[nodiscard]] VjMemArenaMmuGuard& mmu_guard() noexcept { return mmu_; }
    [[nodiscard]] const VjMemArenaMmuGuard& mmu_guard() const noexcept { return mmu_; }

    [[nodiscard]] VjOsExceptionContext& exception_context() noexcept { return exceptions_; }
    [[nodiscard]] const VjOsExceptionContext& exception_context() const noexcept { return exceptions_; }

    [[nodiscard]] uint64_t frames_ticked() const noexcept { return frames_ticked_; }
    [[nodiscard]] const HleDispatchBootConfig& boot_config() const noexcept { return boot_cfg_; }
    [[nodiscard]] HleDispatchSnapshot snapshot() const noexcept;

private:
    void sync_card_exi_presence() noexcept;
    [[nodiscard]] uint64_t total_exception_dispatches() const noexcept;

    HleDispatchBootConfig boot_cfg_{};
    VjOsThreadScheduler   scheduler_{};
    VjExiRtcSramBus       exi_{};
    VjSiPadController     si_pad_{};
    VjCardMultislotBroker card_{};
    VjMemArenaMmuGuard    mmu_{};
    VjOsExceptionContext  exceptions_{};
    uint64_t              frames_ticked_ = 0ull;
};

} // namespace vj::runtime
