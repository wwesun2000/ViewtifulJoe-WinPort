// ============================================================================
// Viewtiful Joe WinPort — Wave 4 Step 1 E2E Diagnostic Suite
// Exercises the 8 already-merged Step 1 runtime & MCP modules in a single
// lockstep boot-to-VFX diagnostic scenario:
//   VjOsThreadScheduler, VjExiRtcSramBus, VjSiPadController, VjPpcPsSemantics,
//   VjMemArenaMmuGuard, VjDspAdpcmDecoder, VjMcpStructInspector, VjMcpScriptRunner
// ============================================================================

#include "../../src/runtime/vj_dsp_adpcm_decoder.hpp"
#include "../../src/runtime/vj_exi_rtc_sram_bus.hpp"
#include "../../src/runtime/vj_mem_arena_mmu_guard.hpp"
#include "../../src/runtime/vj_os_thread_scheduler.hpp"
#include "../../src/runtime/vj_ppc_ps_semantics.hpp"
#include "../../src/runtime/vj_si_pad_controller.hpp"
#include "../../src/mcp/vj_mcp_script_runner.hpp"
#include "../../src/mcp/vj_mcp_struct_inspector.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <span>
#include <string>
#include <vector>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check((expr), #expr)

void write_be_u32_mem(std::vector<uint8_t>& mem, uint32_t vaddr, uint32_t val) noexcept {
    const uint32_t off = vaddr & 0x01FFFFFFu;
    if (static_cast<size_t>(off) + 4u > mem.size()) {
        return;
    }
    mem[off + 0u] = static_cast<uint8_t>((val >> 24u) & 0xFFu);
    mem[off + 1u] = static_cast<uint8_t>((val >> 16u) & 0xFFu);
    mem[off + 2u] = static_cast<uint8_t>((val >> 8u) & 0xFFu);
    mem[off + 3u] = static_cast<uint8_t>(val & 0xFFu);
}

void write_be_f32_mem(std::vector<uint8_t>& mem, uint32_t vaddr, float val) noexcept {
    uint32_t bits = 0u;
    std::memcpy(&bits, &val, sizeof(bits));
    write_be_u32_mem(mem, vaddr, bits);
}

uint32_t read_be_u32_mem(const std::vector<uint8_t>& mem, uint32_t vaddr) noexcept {
    const uint32_t off = vaddr & 0x01FFFFFFu;
    if (static_cast<size_t>(off) + 4u > mem.size()) {
        return 0u;
    }
    return (static_cast<uint32_t>(mem[off + 0u]) << 24u) |
           (static_cast<uint32_t>(mem[off + 1u]) << 16u) |
           (static_cast<uint32_t>(mem[off + 2u]) << 8u) |
           static_cast<uint32_t>(mem[off + 3u]);
}

class LockstepWave4Target final : public vj::mcp::IMcpDebugTarget {
public:
    static constexpr uint16_t kSlowButtonMask = 0x0040u;

    LockstepWave4Target()
        : mem1_(vj::mcp::struct_insp_anchors::kMem1SizeBytes, uint8_t{0u}) {}

    bool mcp_boot(const std::string& iso_path, std::string& out_msg) override {
        iso_path_ = iso_path;
        booted_   = true;
        frame_count_ = 0u;
        insn_count_  = 0ull;
        vi_alarm_fires_ = 0u;

        // 1. EXI RTC + 64-byte Boot SRAM configuration
        exi_.reset();
        exi_.set_rtc_seconds(1000000u);
        exi_.set_sram_counter_bias(3600);
        exi_.set_sram_progressive_scan(true);
        exi_.set_sram_sound_mode(vj::runtime::VjExiSoundMode::DolbyProLogicII);
        exi_.set_sram_language(vj::runtime::VjExiSramLanguage::English);

        // 2. MMU Arena & Locked-L1 setup
        mmu_.reset();
        mmu_.set_locked_l1_enabled(true);
        g_sys_va_ = mmu_.os_alloc_from_mem1_arena_lo(0x1C00u, 32u);
        g_title_va_ = mmu_.os_alloc_from_mem1_arena_lo(
            vj::mcp::struct_insp_anchors::kGTitleCtxSize, 32u
        );
        const uint32_t stack_bottom = mmu_.os_alloc_from_mem1_arena_hi(0x4000u, 32u);
        main_stack_bottom_ = stack_bottom;
        main_stack_top_    = stack_bottom + 0x4000u;
        (void)mmu_.register_stack_guard(1u, main_stack_bottom_, main_stack_top_, 256u);

        // Populate verified MEM1 anchors for VjMcpStructInspector
        using namespace vj::mcp::struct_insp_anchors;
        write_be_u32_mem(mem1_, kGSysPtrAddr, g_sys_va_);
        write_be_u32_mem(mem1_, kGTitleCtxPtrAddr, g_title_va_);
        write_be_f32_mem(mem1_, g_sys_va_ + kGSysOffViewportX, 0.0f);
        write_be_f32_mem(mem1_, g_sys_va_ + kGSysOffViewportY, 0.0f);
        write_be_f32_mem(mem1_, g_sys_va_ + kGSysOffViewportW, 640.0f);
        write_be_f32_mem(mem1_, g_sys_va_ + kGSysOffViewportH, 480.0f);
        write_be_u32_mem(mem1_, g_sys_va_ + kGSysOffXfbFrontPtr, kMem1CachedBase | 0x01000000u);
        write_be_u32_mem(mem1_, g_sys_va_ + kGSysOffXfbBackPtr, kMem1CachedBase | 0x01100000u);
        write_be_u32_mem(mem1_, g_sys_va_ + kGSysOffXfbActiveDrawPtr, kMem1CachedBase | 0x01100000u);
        write_be_u32_mem(mem1_, g_sys_va_ + kGSysOffDifficultyUnlocks, kUnlockBitVRated);
        write_be_f32_mem(mem1_, g_sys_va_ + kGSysOffCameraFovyDeg, 45.0f);

        const uint32_t title_off = g_title_va_ & 0x01FFFFFFu;
        mem1_[title_off + kTitleOffMajorState]    = 2u;
        mem1_[title_off + kTitleOffSubState]      = 1u;
        mem1_[title_off + kTitleOffProgScanState] = 1u;
        mem1_[title_off + kTitleOffDifficultyReady] = 1u;
        write_be_u32_mem(mem1_, g_title_va_ + kTitleOffTitleMenuPhase, 3u);

        // 3. OS Thread Scheduler & VI Retrace Alarm
        sched_.reset();
        (void)sched_.os_create_thread(1u, 0x00001000u, 0u, main_stack_top_, 0x4000u, 16, false, "main_loop");
        (void)sched_.os_create_thread(2u, 0x00002000u, 0u, main_stack_top_, 0x2000u, 8, false, "vfx_worker");
        (void)sched_.os_init_message_queue(10u, 4u);
        (void)sched_.os_create_alarm(100u);
        (void)sched_.os_set_periodic_alarm(
            100u,
            vj::runtime::kOsSchedTicksPerViRetrace,
            vj::runtime::kOsSchedTicksPerViRetrace,
            [this](uint32_t, uint64_t, uint32_t) { ++vi_alarm_fires_; },
            1u
        );
        (void)sched_.os_resume_thread(1u);

        // 4. SI Pad Controller Port 0
        si_pad_.reset();
        (void)si_pad_.connect_port(0u);
        (void)si_pad_.calibrate_origin(0u);

        // 5. PPC Paired-Singles & WGP
        ps_.reset();
        ps_.set_hid2(
            vj::runtime::kPsSemHid2LsqeBit |
            vj::runtime::kPsSemHid2WpeBit |
            vj::runtime::kPsSemHid2PseBit
        );
        vj::runtime::PsSemGqrConfig gqr0{};
        gqr0.load_scale  = 4;
        gqr0.load_type   = vj::runtime::PsSemGqrType::S16;
        gqr0.store_scale = 4;
        gqr0.store_type  = vj::runtime::PsSemGqrType::S16;
        (void)ps_.set_gqr_config(0u, gqr0);

        // 6. DSP-ADPCM Decoder
        adpcm_.reset();
        const std::array<int16_t, vj::runtime::kDspAdpcmCoeffCount> coeffs{
            0, 0, 2048, 0, 0, 2048, 1024, 1024,
            1536, -512, 1792, -768, 2048, -1024, 1280, -256
        };
        adpcm_.configure(coeffs, 0, 0);

        out_msg = "booted_ok";
        return true;
    }

    bool mcp_reset(std::string& out_msg) override {
        return mcp_boot(iso_path_, out_msg);
    }

    uint32_t mcp_step_frames(
        uint32_t count,
        uint32_t max_insns_per_frame,
        std::string& out_summary
    ) override {
        using namespace vj::mcp::struct_insp_anchors;
        for (uint32_t i = 0u; i < count; ++i) {
            ++frame_count_;
            insn_count_ += static_cast<uint64_t>(max_insns_per_frame > 0u ? 1000u : 500u);

            // Advance OS scheduler VI retrace & EXI RTC timebase
            (void)sched_.on_vi_retrace();
            exi_.advance_timebase_ticks(vj::runtime::kOsSchedTicksPerViRetrace);

            // Poll SI Port 0 & mirror edges into MEM1 (+0x26F7B4)
            (void)si_pad_.poll_port(0u);
            (void)si_pad_.mirror_edges_to_mem1(
                0u,
                std::span<uint8_t>(mem1_.data(), mem1_.size()),
                kPort0HeldAddr & 0x01FFFFFFu
            );
            si_pad_.step_all_motors();

            // Update g_sys counters and VFX bitmask when Slow button is held
            const auto edges = si_pad_.edge_state(0u);
            if ((edges.held & kSlowButtonMask) != 0u) {
                vfx_flags_ = kVfxBitSlow | kVfxBitZoom;
                (void)si_pad_.enqueue_motor_command(0u, vj::runtime::SiPadCtrlMotorCmd::Rumble, 2u);
            }
            write_be_u32_mem(mem1_, g_sys_va_ + kGSysOffMainLoopFrameCount, frame_count_);
            write_be_u32_mem(mem1_, g_sys_va_ + kGSysOffLastViRetraceCount, static_cast<uint32_t>(vi_alarm_fires_));
            write_be_u32_mem(mem1_, g_sys_va_ + kGSysOffVfxActiveBitmask, vfx_flags_);
            write_be_u32_mem(mem1_, g_title_va_ + kTitleOffIntroFrameCounter, frame_count_);
        }
        out_summary = "stepped";
        return count;
    }

    bool mcp_inject_pad(const vj::mcp::PadInjectState& pad, std::string& out_msg) override {
        vj::runtime::SiPadCtrlRawInput raw{};
        raw.buttons    = pad.buttons;
        raw.stick_x    = static_cast<uint8_t>(128 + static_cast<int32_t>(pad.stick_x));
        raw.stick_y    = static_cast<uint8_t>(128 + static_cast<int32_t>(pad.stick_y));
        raw.substick_x = static_cast<uint8_t>(128 + static_cast<int32_t>(pad.cstick_x));
        raw.substick_y = static_cast<uint8_t>(128 + static_cast<int32_t>(pad.cstick_y));
        raw.trigger_l  = pad.trigger_l;
        raw.trigger_r  = pad.trigger_r;
        const bool ok = si_pad_.set_raw_input(static_cast<uint8_t>(pad.port), raw);
        out_msg = ok ? "pad_injected" : "invalid_port";
        return ok;
    }

    vj::mcp::FramebufferInfo mcp_framebuffer_info() const override {
        vj::mcp::FramebufferInfo fb{};
        fb.width       = 1280u;
        fb.height      = 720u;
        fb.format      = "RGBA8";
        fb.frame_count = frame_count_;
        // Stable deterministic hash once VFX is active so CRC32 stability check passes
        fb.hash_fnv1a  = (vfx_flags_ != 0u) ? 0xCAFEBABE12345678ull : 0x1122334455667788ull;
        fb.has_pixels  = booted_;
        return fb;
    }

    bool mcp_save_screenshot_bmp(
        const std::string&,
        vj::mcp::FramebufferInfo& out_info,
        std::string& out_err
    ) const override {
        out_info = mcp_framebuffer_info();
        out_err.clear();
        return booted_;
    }

    bool mcp_read_be_u32(uint32_t vaddr, uint32_t& out_val, std::string& out_err) const override {
        if (!vj::mcp::VjMcpStructInspector::is_valid_mem1_range(vaddr, 4u)) {
            out_err = "out_of_range";
            return false;
        }
        out_val = read_be_u32_mem(mem1_, vaddr);
        out_err.clear();
        return true;
    }

    bool mcp_write_be_u32(uint32_t vaddr, uint32_t val, std::string& out_err) override {
        if (!vj::mcp::VjMcpStructInspector::is_valid_mem1_range(vaddr, 4u)) {
            out_err = "out_of_range";
            return false;
        }
        write_be_u32_mem(mem1_, vaddr, val);
        out_err.clear();
        return true;
    }

    vj::mcp::RegSnapshot mcp_read_regs() const override {
        vj::mcp::RegSnapshot r{};
        r.pc          = 0x00001000u;
        r.tb_ticks    = sched_.current_tick();
        r.insn_count  = insn_count_;
        r.frame_count = frame_count_;
        return r;
    }

    vj::mcp::GxDiagInfo mcp_gx_diag() const override {
        vj::mcp::GxDiagInfo g{};
        g.fifo_bytes    = ps_.stats().wgp_bytes_in;
        g.fifo_writes   = ps_.stats().wgp_bursts_out;
        g.frame_count   = frame_count_;
        g.aspect_mode   = 1u; // 16:9 widescreen
        g.target_aspect = 16.0f / 9.0f;
        return g;
    }

    vj::mcp::IsoInfo mcp_iso_info() const override {
        vj::mcp::IsoInfo info{};
        info.loaded  = booted_;
        info.path    = iso_path_;
        info.game_id = "GVFJ08";
        info.title   = "Viewtiful Joe Synthetic E2E";
        return info;
    }

    std::vector<std::string> mcp_list_fst(const std::string&, size_t) const override {
        return {"opening.bnr", "stage01.dat"};
    }

    bool mcp_read_be_range(
        uint32_t vaddr,
        uint32_t length,
        std::vector<uint8_t>& out_bytes,
        std::string& out_err
    ) const override {
        if (!vj::mcp::VjMcpStructInspector::is_valid_mem1_range(vaddr, length)) {
            out_err = "out_of_range";
            return false;
        }
        const uint32_t off = vaddr & 0x01FFFFFFu;
        out_bytes.assign(mem1_.begin() + off, mem1_.begin() + off + length);
        out_err.clear();
        return true;
    }

    vj::mcp::L10nDiagInfo mcp_l10n_diag() const override {
        vj::mcp::L10nDiagInfo l{};
        l.frame_count = frame_count_;
        return l;
    }

    vj::mcp::AudioDiagInfo mcp_audio_diag() const override {
        vj::mcp::AudioDiagInfo a{};
        a.mixed_frames = adpcm_.state().frames_decoded;
        return a;
    }

    vj::mcp::RuntimeDiagInfo mcp_runtime_diag() const override {
        vj::mcp::RuntimeDiagInfo rt{};
        rt.pc                   = 0x00001000u;
        rt.frame_count          = frame_count_;
        rt.insn_count           = insn_count_;
        rt.active_thread_count  = sched_.stats().live_thread_count;
        rt.arena_lo             = mmu_.os_get_mem1_arena_lo();
        rt.arena_hi             = mmu_.os_get_mem1_arena_hi();
        rt.free_arena_bytes     = mmu_.arena_free_bytes();
        rt.vfx_mode_flags       = vfx_flags_;
        rt.vfx_slow_active      = (vfx_flags_ & vj::mcp::struct_insp_anchors::kVfxBitSlow) != 0u;
        rt.vfx_mach_speed_active      = (vfx_flags_ & vj::mcp::struct_insp_anchors::kVfxBitMach) != 0u;
        rt.vfx_zoom_active      = (vfx_flags_ & vj::mcp::struct_insp_anchors::kVfxBitZoom) != 0u;
        return rt;
    }

    // Direct accessors for E2E module verification
    std::vector<uint8_t>&             mem1() noexcept { return mem1_; }
    vj::runtime::VjMemArenaMmuGuard&  mmu() noexcept { return mmu_; }
    vj::runtime::VjExiRtcSramBus&     exi() noexcept { return exi_; }
    vj::runtime::VjOsThreadScheduler& sched() noexcept { return sched_; }
    vj::runtime::VjSiPadController&   si_pad() noexcept { return si_pad_; }
    vj::runtime::VjPpcPsSemantics&    ps() noexcept { return ps_; }
    vj::runtime::VjDspAdpcmDecoder&   adpcm() noexcept { return adpcm_; }
    uint32_t                          g_sys_va() const noexcept { return g_sys_va_; }
    uint32_t                          main_stack_bottom() const noexcept { return main_stack_bottom_; }
    uint32_t                          main_stack_top() const noexcept { return main_stack_top_; }
    uint32_t                          vi_alarm_fires() const noexcept { return vi_alarm_fires_; }

private:
    std::vector<uint8_t>             mem1_;
    vj::runtime::VjMemArenaMmuGuard  mmu_;
    vj::runtime::VjExiRtcSramBus     exi_;
    vj::runtime::VjOsThreadScheduler sched_;
    vj::runtime::VjSiPadController   si_pad_;
    vj::runtime::VjPpcPsSemantics    ps_;
    vj::runtime::VjDspAdpcmDecoder   adpcm_;

    std::string iso_path_{};
    bool        booted_            = false;
    uint32_t    frame_count_       = 0u;
    uint64_t    insn_count_        = 0ull;
    uint32_t    g_sys_va_          = 0u;
    uint32_t    g_title_va_        = 0u;
    uint32_t    main_stack_bottom_ = 0u;
    uint32_t    main_stack_top_    = 0u;
    uint32_t    vfx_flags_         = 0u;
    uint32_t    vi_alarm_fires_    = 0u;
};

} // namespace

int main() {
    using namespace vj::runtime;
    using namespace vj::mcp;

    LockstepWave4Target target;
    VjMcpScriptRunner runner(target);

    // ------------------------------------------------------------------------
    // Stage 1: Full MCP ScriptRunner boot -> pad inject -> VFX -> CRC32 sequence
    // ------------------------------------------------------------------------
    PadInjectState slow_pad{};
    slow_pad.port      = 0u;
    slow_pad.buttons   = LockstepWave4Target::kSlowButtonMask;
    slow_pad.stick_x   = 60;
    slow_pad.stick_y   = -40;
    slow_pad.trigger_l = 160u;

    const std::vector<ScriptStep> script{
        VjMcpScriptRunner::make_boot("synthetic/gvfj08_rev0.gcm", "boot_game"),
        VjMcpScriptRunner::make_step_frames(2u, "warmup_2_frames"),
        VjMcpScriptRunner::make_hold_pad(slow_pad, 3u, "hold_vfx_slow"),
        VjMcpScriptRunner::make_wait_u32_mask(
            struct_insp_anchors::kPort0HeldAddr,
            LockstepWave4Target::kSlowButtonMask,
            LockstepWave4Target::kSlowButtonMask,
            8u,
            "wait_port0_slow_bit"
        ),
        VjMcpScriptRunner::make_assert_vfx_nonzero("verify_vfx_active"),
        VjMcpScriptRunner::make_assert_aspect_diag(1u, 1.70f, 1.80f, "verify_16x9_aspect"),
        VjMcpScriptRunner::make_assert_fb_crc32(false, 0u, 2u, "verify_fb_crc32_stable")
    };

    const ScriptRunReport run_rep = runner.run(script, true);
    VJ_CHECK(run_rep.all_passed);
    VJ_CHECK(run_rep.steps_executed == 7u);
    VJ_CHECK(run_rep.steps_passed == 7u);
    VJ_CHECK(run_rep.steps_failed == 0u);
    VJ_CHECK(run_rep.total_frames_stepped >= 5u);

    const uint32_t fb_crc = VjMcpScriptRunner::compute_framebuffer_signature_crc32(
        target.mcp_framebuffer_info()
    );
    VJ_CHECK(fb_crc != 0u);

    // ------------------------------------------------------------------------
    // Stage 2: VjExiRtcSramBus RTC, SRAM boot flags, checksum repair & EXI IMM
    // ------------------------------------------------------------------------
    auto& exi = target.exi();
    const VjExiSramBootFlags boot_flags = exi.read_sram_boot_flags();
    VJ_CHECK(boot_flags.progressive_scan);
    VJ_CHECK(boot_flags.sound_mode == VjExiSoundMode::DolbyProLogicII);
    VJ_CHECK(boot_flags.checksum_valid);
    VJ_CHECK(exi.effective_rtc_seconds() >= 1003600ll);

    // Corrupt SRAM checksum and verify deterministic repair
    exi.sram_raw_mutable()[0u] ^= 0x55u;
    VJ_CHECK(!VjExiRtcSramBus::verify_sram_checksum(exi.sram_raw()));
    VJ_CHECK(exi.validate_and_repair_sram_checksum());
    VJ_CHECK(VjExiRtcSramBus::verify_sram_checksum(exi.sram_raw()));

    // EXI Channel 0 Device 1 RTC immediate read transaction
    uint32_t exi_rtc_val = 0u;
    VJ_CHECK(exi.exi_lock(0u, 7u));
    VJ_CHECK(exi.exi_select(0u, 1u, VjExiClockFreq::Freq8MHz));
    VJ_CHECK(exi.exi_imm_write(0u, kVjExiCmdReadRtc, 4u));
    VJ_CHECK(exi.exi_imm_read(0u, 4u, exi_rtc_val));
    VJ_CHECK(exi_rtc_val == exi.rtc_seconds());
    VJ_CHECK(exi.exi_deselect(0u));
    VJ_CHECK(exi.exi_unlock(0u, 7u));

    // ------------------------------------------------------------------------
    // Stage 3: VjMemArenaMmuGuard translation, Locked-L1 DMA & stack canary
    // ------------------------------------------------------------------------
    auto& mmu = target.mmu();
    const uint32_t uncached_sys = VjMemArenaMmuGuard::to_uncached_va(target.g_sys_va());
    VJ_CHECK(VjMemArenaMmuGuard::are_mem1_aliases(target.g_sys_va(), uncached_sys));
    const MemGuardTranslation tr = mmu.translate(uncached_sys, 64u);
    VJ_CHECK(tr.valid);
    VJ_CHECK(tr.region == MemGuardRegion::Mem1Uncached);
    VJ_CHECK(mmu.dma_locked_l1_cachelines(target.g_sys_va(), kMemGuardLockedL1Base, 64u, false));
    VJ_CHECK(mmu.check_stack_pointer(1u, target.main_stack_top() - 64u, kMemGuardDefaultCanary));
    VJ_CHECK(!mmu.check_stack_pointer(1u, target.main_stack_bottom() + 16u, kMemGuardDefaultCanary));
    VJ_CHECK(mmu.stats().faults_recorded >= 1ull);

    // ------------------------------------------------------------------------
    // Stage 4: VjOsThreadScheduler priority preemption, MsgQueue & VI alarms
    // ------------------------------------------------------------------------
    auto& sched = target.sched();
    VJ_CHECK(target.vi_alarm_fires() >= 5u);
    VJ_CHECK(sched.os_get_current_thread() == 1u);
    VJ_CHECK(sched.os_resume_thread(2u) == 1);
    VJ_CHECK(sched.os_get_current_thread() == 2u); // Priority 8 preempts priority 16
    VJ_CHECK(sched.os_send_message(10u, 0x0000CAFEu, OsSchedMsgFlags::NoBlock) == OsSchedMsgStatus::Delivered);
    uint32_t recv_msg = 0u;
    VJ_CHECK(sched.os_receive_message(10u, recv_msg, OsSchedMsgFlags::NoBlock) == OsSchedMsgStatus::Delivered);
    VJ_CHECK(recv_msg == 0x0000CAFEu);
    VJ_CHECK(sched.os_suspend_thread(2u) == 0);
    VJ_CHECK(sched.os_get_current_thread() == 1u);

    // ------------------------------------------------------------------------
    // Stage 5: VjSiPadController octagonal clamp & rumble motor state
    // ------------------------------------------------------------------------
    // Re-inject slow_pad and step 1 frame because HoldPad + AssertFramebufferCrc32
    // intentionally released the simulated pad at the end of Stage 1.
    std::string pad_reinjection_msg;
    VJ_CHECK(target.mcp_inject_pad(slow_pad, pad_reinjection_msg));
    VJ_CHECK(target.mcp_step_frames(1u, 1000u, pad_reinjection_msg) == 1u);
    const auto pad_snap = target.si_pad().port_snapshot(0u);
    VJ_CHECK(pad_snap.connected);
    VJ_CHECK(pad_snap.poll_count >= 5ull);
    VJ_CHECK((pad_snap.edges.held & LockstepWave4Target::kSlowButtonMask) != 0u);
    VJ_CHECK(pad_snap.motor.commands_applied >= 1ull);

    // ------------------------------------------------------------------------
    // Stage 6: VjPpcPsSemantics Paired-Singles ALU & 32-byte WGP burst flush
    // ------------------------------------------------------------------------
    auto& ps = target.ps();
    const PsSemPair a{2.0f, 3.0f};
    const PsSemPair b{4.0f, 5.0f};
    const PsSemPair c{1.0f, 2.0f};
    const PsSemPair madd = ps.ps_madds0(a, b, c);
    VJ_CHECK(std::fabs(madd.ps0 - 6.0f) < 1e-4f);
    VJ_CHECK(std::fabs(madd.ps1 - 8.0f) < 1e-4f);

    for (uint32_t k = 0u; k < 8u; ++k) {
        VJ_CHECK(ps.wgp_write_f32_be(static_cast<float>(k) * 0.5f));
    }
    std::vector<uint8_t> fifo_out;
    const uint32_t flushed_bursts = ps.wgp_flush_to_fifo_buffer(fifo_out);
    VJ_CHECK(flushed_bursts == 1u);
    VJ_CHECK(fifo_out.size() == kPsSemWgpBurstBytes);

    // ------------------------------------------------------------------------
    // Stage 7: VjDspAdpcmDecoder 8-byte frame decode & DPL-II downmix
    // ------------------------------------------------------------------------
    auto& adpcm = target.adpcm();
    const std::array<uint8_t, 16u> synth_adpcm{
        0x00u, 0x12u, 0x34u, 0x56u, 0x78u, 0x9Au, 0xBCu, 0xDEu,
        0x10u, 0x21u, 0x43u, 0x65u, 0x87u, 0xA9u, 0xCBu, 0xEDu
    };
    std::vector<int16_t> pcm_out;
    const size_t decoded_frames = adpcm.decode_frames(synth_adpcm, pcm_out);
    VJ_CHECK(decoded_frames == 2u);
    VJ_CHECK(pcm_out.size() == 2u * kDspAdpcmSamplesPerFrame);

    const DspAdpcmSurround51Frame surr{0.5f, 0.5f, 0.25f, 0.1f, 0.2f, -0.2f};
    const DspAdpcmStereoFrame stereo = VjDspAdpcmDecoder::downmix_51_to_stereo(
        surr, DspAdpcmMixMode::DolbyProLogicII
    );
    const auto pcm_pair = VjDspAdpcmDecoder::quantize_stereo_pcm16(stereo);
    VJ_CHECK(std::isfinite(stereo.left) && std::isfinite(stereo.right));
    VJ_CHECK(pcm_pair[0u] != 0 || pcm_pair[1u] != 0);

    // ------------------------------------------------------------------------
    // Stage 8: VjMcpStructInspector live MEM1 inspection & JSON serialization
    // ------------------------------------------------------------------------
    VjMcpStructInspector inspector(
        VjMcpStructInspector::make_flat_mem1_reader(target.mem1())
    );
    const StructInspFullReport full = inspector.inspect_all();
    VJ_CHECK(full.g_sys.valid);
    VJ_CHECK(full.g_sys.vfx_slow_active);
    VJ_CHECK(full.g_sys.vfx_zoom_active);
    VJ_CHECK(full.g_sys.unlocked_v_rated);
    VJ_CHECK(full.g_sys.main_loop_frame_counter >= 5u);
    VJ_CHECK(full.g_title_ctx.valid);
    VJ_CHECK(full.g_title_ctx.title_major_state == 2u);
    VJ_CHECK(full.g_title_ctx.prog_scan_state == 1u);
    VJ_CHECK(full.port0_pad.valid);
    VJ_CHECK((full.port0_pad.held_mask & LockstepWave4Target::kSlowButtonMask) != 0u);

    const std::string json_report = inspector.format_full_report_json(full);
    VJ_CHECK(json_report.find("\"vfx_slow\":true") != std::string::npos);
    VJ_CHECK(json_report.find("\"prog_scan_state\":1") != std::string::npos);

    std::cout << "Wave4 Step 1 Runtime+MCP E2E tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
