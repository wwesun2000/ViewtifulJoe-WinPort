#include "vj_w7_runtime_live_wiring_hub.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <sstream>

namespace vj::runtime {

namespace {

constexpr uint32_t kExpectedPerFrameHleSteps = 10u; // 10 verified per_frame_tick_order stages in re_anchors_phase4_gameplay.json

} // namespace

VjW7RuntimeLiveWiringHub::~VjW7RuntimeLiveWiringHub() {
    if (booted_ && !shutdown_completed_) {
        (void)shutdown_cleanly();
    }
}

void VjW7RuntimeLiveWiringHub::set_subsystem_bindings(const W7RuntimeSubsystemBindings& bindings) noexcept {
    bindings_ = bindings;
}

void VjW7RuntimeLiveWiringHub::set_external_hooks(W7RuntimeExternalHooks hooks) {
    hooks_ = std::move(hooks);
}

bool VjW7RuntimeLiveWiringHub::translate_mem1_offset(uint32_t guest_vaddr, size_t& out_offset) const noexcept {
    if ((guest_vaddr & 0x3u) != 0u) {
        return false;
    }
    const uint32_t mem_size = cfg_.mem1_size;
    if (mem_size < 4u) {
        return false;
    }
    if (guest_vaddr >= cfg_.mem1_base && guest_vaddr <= (cfg_.mem1_base + mem_size - 4u)) {
        out_offset = static_cast<size_t>(guest_vaddr - cfg_.mem1_base);
        return true;
    }
    if (guest_vaddr >= kW7Mem1UncachedBase && guest_vaddr <= (kW7Mem1UncachedBase + mem_size - 4u)) {
        out_offset = static_cast<size_t>(guest_vaddr - kW7Mem1UncachedBase);
        return true;
    }
    return false;
}

void VjW7RuntimeLiveWiringHub::register_verified_phase4_anchors() {
    anchors_.clear();
    anchors_.reserve(16u);

    anchors_.push_back({"r13_sda1_base",        kW7AnchorR13Sda1Base,      4u,   "global"});
    anchors_.push_back({"r2_sda2_base",         kW7AnchorR2Sda2Base,       4u,   "global"});
    anchors_.push_back({"g_sys_ptr_addr",       kW7AnchorGSysPtrAddr,      4u,   "global"});
    anchors_.push_back({"g_sys_flags_addr",     kW7AnchorGSysFlagsAddr,    4u,   "global"});
    anchors_.push_back({"g_gx_fifo_buf_addr",   kW7AnchorGGxFifoBufAddr,   4u,   "global"});
    anchors_.push_back({"g_gx_fifo_obj_addr",   kW7AnchorGGxFifoObjAddr,   4u,   "global"});
    anchors_.push_back({"g_card_work_ptr_addr", kW7AnchorGCardWorkPtrAddr, 4u,   "global"});
    anchors_.push_back({"g_title_ctx_ptr_addr", kW7AnchorGTitleCtxPtrAddr, 4u,   "global"});
    anchors_.push_back({"g_title_ctx_bss_addr", kW7AnchorGTitleCtxBssAddr, 664u, "title_fsm"});
    anchors_.push_back({"port0_held_addr",      kW7AnchorPort0HeldAddr,    4u,   "input"});
    anchors_.push_back({"port0_trig_addr",      kW7AnchorPort0TrigAddr,    4u,   "input"});
    anchors_.push_back({"port0_release_addr",   kW7AnchorPort0ReleaseAddr, 4u,   "input"});
    anchors_.push_back({"port0_repeat_addr",    kW7AnchorPort0RepeatAddr,  4u,   "input"});
    anchors_.push_back({"main_loop_entry",      0x800E1D58u,               4u,   "code_entry"});
    anchors_.push_back({"c_mtx_perspective",    0x80003E6Cu,               4u,   "code_entry"});
    anchors_.push_back({"vfx_pass0_dispatch",   0x801AA990u,               4u,   "code_entry"});
}

void VjW7RuntimeLiveWiringHub::initialize_synthetic_mem1() {
    synthetic_mem1_.assign(cfg_.mem1_size, 0u);
    using_synthetic_mem1_ = true;

    const uint32_t g_sys_addr = cfg_.synthetic_g_sys_addr;
    (void)write_mem1_u32_be(kW7AnchorGSysPtrAddr, g_sys_addr);
    (void)write_mem1_u32_be(kW7AnchorGSysFlagsAddr, 0u);
    (void)write_mem1_u32_be(kW7AnchorGTitleCtxPtrAddr, kW7AnchorGTitleCtxBssAddr);

    // Seed verified g_sys viewport & camera defaults (640x480, 45.0 deg FOVY)
    (void)write_mem1_u32_be(g_sys_addr + kW7GSysOffViewportX, 0u);
    (void)write_mem1_u32_be(g_sys_addr + kW7GSysOffViewportY, 0u);
    (void)write_mem1_u32_be(g_sys_addr + kW7GSysOffViewportW, 640u);
    (void)write_mem1_u32_be(g_sys_addr + kW7GSysOffViewportH, 480u);
    (void)write_mem1_u32_be(g_sys_addr + kW7GSysOffMainLoopFrame, 0u);
    (void)write_mem1_u32_be(g_sys_addr + kW7GSysOffLastViRetrace, 0u);
    (void)write_mem1_u32_be(g_sys_addr + kW7GSysOffVfxActiveBitmask, kW7VfxNone);

    float default_fovy = 45.0f;
    uint32_t fovy_bits = 0u;
    std::memcpy(&fovy_bits, &default_fovy, sizeof(uint32_t));
    (void)write_mem1_u32_be(g_sys_addr + kW7GSysOffCameraFovyDeg, fovy_bits);

    // Reset counters after synthetic boot seeding
    total_mem1_writes_ = 0ull;
    total_mem1_reads_  = 0ull;
}

uint32_t VjW7RuntimeLiveWiringHub::resolve_g_sys_base() const noexcept {
    uint32_t ptr = 0u;
    if (read_mem1_u32_be(kW7AnchorGSysPtrAddr, ptr) && ptr >= cfg_.mem1_base && ptr < (cfg_.mem1_base + cfg_.mem1_size - 0x2000u)) {
        return ptr;
    }
    return cfg_.synthetic_g_sys_addr;
}

bool VjW7RuntimeLiveWiringHub::attach_and_boot(const W7RuntimeWiringConfig& cfg, std::string& out_error) {
    out_error.clear();

    if (cfg.game_id.empty()) {
        out_error = "W7RuntimeWiringConfig.game_id must not be empty.";
        return false;
    }
    if (cfg.mem1_size < 0x00400000u || cfg.mem1_size > 0x01800000u) {
        out_error = "W7RuntimeWiringConfig.mem1_size out of valid GameCube MEM1 bounds.";
        return false;
    }
    if (cfg.text_start >= cfg.text_end || cfg.arena_lo >= cfg.arena_hi) {
        out_error = "Invalid GVFJ08 text or arena memory layout bounds.";
        return false;
    }
    if (cfg.ticks_per_frame == 0ull) {
        out_error = "ticks_per_frame must be greater than zero.";
        return false;
    }

    cfg_ = cfg;
    booted_ = false;
    shutdown_completed_ = false;
    using_synthetic_mem1_ = false;
    pads_ = {};
    frames_stepped_ = 0ull;
    vi_retrace_count_ = 0u;
    os_timebase_ticks_ = 0ull;
    total_hle_dispatches_ = 0ull;
    total_pad_injections_ = 0ull;
    total_mem1_reads_ = 0ull;
    total_mem1_writes_ = 0ull;
    slow_frames_ = 0ull;
    mach_frames_ = 0ull;
    zoom_frames_ = 0ull;
    last_vfx_bitmask_ = kW7VfxNone;
    cumulative_dt_ms_ = 0.0;

    if (cfg_.register_phase4_anchors) {
        register_verified_phase4_anchors();
    } else {
        anchors_.clear();
    }

    bool host_booted = false;
    if (hooks_.on_boot_host) {
        std::string host_err;
        host_booted = hooks_.on_boot_host(cfg_.iso_path, host_err);
        if (!host_booted && !cfg_.allow_synthetic_mem1_fallback) {
            out_error = host_err.empty() ? "External host boot hook failed." : host_err;
            return false;
        }
    }

    if (!host_booted) {
        if (!cfg_.allow_synthetic_mem1_fallback) {
            out_error = "No live host boot hook succeeded and synthetic MEM1 fallback is disabled.";
            return false;
        }
        initialize_synthetic_mem1();
    }

    booted_ = true;
    return true;
}

W7RuntimeFrameOutcome VjW7RuntimeLiveWiringHub::step_unified_frame(uint64_t frame_index, double dt_ms) {
    W7RuntimeFrameOutcome outcome{};
    outcome.frame_index = frame_index;
    outcome.dt_ms = dt_ms;

    if (!booted_ || shutdown_completed_) {
        outcome.ok = false;
        outcome.diagnostic = "Runtime wiring hub is not booted or has already been shut down.";
        return outcome;
    }
    if (!std::isfinite(dt_ms) || dt_ms <= 0.0 || dt_ms > 1000.0) {
        outcome.ok = false;
        outcome.diagnostic = "Invalid dt_ms for unified frame step.";
        return outcome;
    }

    // 1. Latch virtual pad edges for Port 0 and mirror to verified MEM1 pad addresses
    auto& p0 = pads_[0];
    p0.buttons_trig    = static_cast<uint16_t>(p0.buttons_held & static_cast<uint16_t>(~p0.buttons_prev));
    p0.buttons_release = static_cast<uint16_t>(p0.buttons_prev & static_cast<uint16_t>(~p0.buttons_held));
    p0.buttons_prev    = p0.buttons_held;

    (void)write_mem1_u32_be(kW7AnchorPort0HeldAddr, static_cast<uint32_t>(p0.buttons_held));
    (void)write_mem1_u32_be(kW7AnchorPort0TrigAddr, static_cast<uint32_t>(p0.buttons_trig));
    (void)write_mem1_u32_be(kW7AnchorPort0ReleaseAddr, static_cast<uint32_t>(p0.buttons_release));
    (void)write_mem1_u32_be(kW7AnchorPort0RepeatAddr, static_cast<uint32_t>(p0.buttons_held));

    // 2. Derive VFX film-effect bitmask from Port 0 L/R/Z or externally written g_sys+0xAB8
    uint32_t vfx_mask = kW7VfxNone;
    if ((p0.buttons_held & kW7PadBitSlow) != 0u) {
        vfx_mask |= kW7VfxSlow;
    }
    if ((p0.buttons_held & kW7PadBitMach) != 0u) {
        vfx_mask |= kW7VfxMach;
    }
    if ((p0.buttons_held & kW7PadBitZoom) != 0u) {
        vfx_mask |= kW7VfxZoom;
    }

    const uint32_t g_sys_base = resolve_g_sys_base();
    if (vfx_mask == kW7VfxNone) {
        uint32_t mem_vfx = 0u;
        if (read_mem1_u32_be(g_sys_base + kW7GSysOffVfxActiveBitmask, mem_vfx)) {
            vfx_mask = (mem_vfx & (kW7VfxSlow | kW7VfxMach | kW7VfxZoom));
        }
    } else {
        (void)write_mem1_u32_be(g_sys_base + kW7GSysOffVfxActiveBitmask, vfx_mask);
    }

    // 3. Advance OS TimeBase & VI retrace parity
    os_timebase_ticks_ += cfg_.ticks_per_frame;
    ++vi_retrace_count_;
    ++frames_stepped_;
    cumulative_dt_ms_ += dt_ms;

    (void)write_mem1_u32_be(g_sys_base + kW7GSysOffMainLoopFrame, static_cast<uint32_t>(frames_stepped_));
    (void)write_mem1_u32_be(g_sys_base + kW7GSysOffLastViRetrace, vi_retrace_count_);

    // 4. Dispatch HLE & subsystem hooks
    uint32_t hle_count = kExpectedPerFrameHleSteps;
    if (hooks_.on_dispatch_hle) {
        hle_count = hooks_.on_dispatch_hle(frame_index, cfg_.insn_budget_per_frame);
    }
    total_hle_dispatches_ += hle_count;

    if (hooks_.on_step_subsystems) {
        if (!hooks_.on_step_subsystems(frame_index, vfx_mask, dt_ms)) {
            outcome.ok = false;
            outcome.diagnostic = "External subsystem step hook returned false.";
            return outcome;
        }
    }

    // 5. Track VFX film-effect counters
    last_vfx_bitmask_ = vfx_mask;
    if ((vfx_mask & kW7VfxSlow) != 0u) {
        ++slow_frames_;
    }
    if ((vfx_mask & kW7VfxMach) != 0u) {
        ++mach_frames_;
    }
    if ((vfx_mask & kW7VfxZoom) != 0u) {
        ++zoom_frames_;
    }

    // 6. Check verified soft-reset flag at g_sys_flags_addr (0x80338F94)
    uint32_t sys_flags = 0u;
    bool soft_reset = false;
    if (read_mem1_u32_be(kW7AnchorGSysFlagsAddr, sys_flags)) {
        soft_reset = ((sys_flags & kW7SoftResetMask) == kW7SoftResetTarget);
    }

    outcome.ok                    = true;
    outcome.os_timebase_ticks     = os_timebase_ticks_;
    outcome.vi_retrace_count      = vi_retrace_count_;
    outcome.hle_hooks_dispatched  = hle_count;
    outcome.active_vfx_bitmask    = vfx_mask;
    outcome.slow_active           = (vfx_mask & kW7VfxSlow) != 0u;
    outcome.mach_active           = (vfx_mask & kW7VfxMach) != 0u;
    outcome.zoom_active           = (vfx_mask & kW7VfxZoom) != 0u;
    outcome.port0_buttons_held    = p0.buttons_held;
    outcome.port0_buttons_trig    = p0.buttons_trig;
    outcome.port0_buttons_release = p0.buttons_release;
    outcome.soft_reset_requested  = soft_reset;
    outcome.diagnostic            = "ok";
    return outcome;
}

bool VjW7RuntimeLiveWiringHub::inject_virtual_pad(
    uint8_t port,
    uint16_t gc_buttons_mask,
    int8_t stick_x,
    int8_t stick_y
) {
    if (!booted_ || shutdown_completed_ || port >= pads_.size()) {
        return false;
    }

    auto& pad = pads_[port];
    pad.buttons_held = gc_buttons_mask;
    pad.stick_x      = stick_x;
    pad.stick_y      = stick_y;
    ++total_pad_injections_;

    if (port == 0u) {
        uint32_t vfx_mask = kW7VfxNone;
        if ((gc_buttons_mask & kW7PadBitSlow) != 0u) {
            vfx_mask |= kW7VfxSlow;
        }
        if ((gc_buttons_mask & kW7PadBitMach) != 0u) {
            vfx_mask |= kW7VfxMach;
        }
        if ((gc_buttons_mask & kW7PadBitZoom) != 0u) {
            vfx_mask |= kW7VfxZoom;
        }
        const uint32_t g_sys_base = resolve_g_sys_base();
        (void)write_mem1_u32_be(g_sys_base + kW7GSysOffVfxActiveBitmask, vfx_mask);
        (void)write_mem1_u32_be(kW7AnchorPort0HeldAddr, static_cast<uint32_t>(gc_buttons_mask));
    }

    if (hooks_.on_inject_pad) {
        return hooks_.on_inject_pad(port, gc_buttons_mask, stick_x, stick_y);
    }
    return true;
}

bool VjW7RuntimeLiveWiringHub::read_mem1_u32_be(uint32_t guest_vaddr, uint32_t& out_val) const noexcept {
    if (hooks_.on_read_mem1_u32_be) {
        const bool ok = hooks_.on_read_mem1_u32_be(guest_vaddr, out_val);
        if (ok) {
            ++total_mem1_reads_;
        }
        return ok;
    }
    if (!using_synthetic_mem1_) {
        return false;
    }
    size_t offset = 0u;
    if (!translate_mem1_offset(guest_vaddr, offset)) {
        return false;
    }
    if (offset + 4u > synthetic_mem1_.size()) {
        return false;
    }
    const uint32_t b0 = static_cast<uint32_t>(synthetic_mem1_[offset + 0u]);
    const uint32_t b1 = static_cast<uint32_t>(synthetic_mem1_[offset + 1u]);
    const uint32_t b2 = static_cast<uint32_t>(synthetic_mem1_[offset + 2u]);
    const uint32_t b3 = static_cast<uint32_t>(synthetic_mem1_[offset + 3u]);
    out_val = (b0 << 24u) | (b1 << 16u) | (b2 << 8u) | b3;
    ++total_mem1_reads_;
    return true;
}

bool VjW7RuntimeLiveWiringHub::write_mem1_u32_be(uint32_t guest_vaddr, uint32_t val) noexcept {
    if (hooks_.on_write_mem1_u32_be) {
        const bool ok = hooks_.on_write_mem1_u32_be(guest_vaddr, val);
        if (ok) {
            ++total_mem1_writes_;
        }
        return ok;
    }
    if (!using_synthetic_mem1_) {
        return false;
    }
    size_t offset = 0u;
    if (!translate_mem1_offset(guest_vaddr, offset)) {
        return false;
    }
    if (offset + 4u > synthetic_mem1_.size()) {
        return false;
    }
    synthetic_mem1_[offset + 0u] = static_cast<uint8_t>((val >> 24u) & 0xFFu);
    synthetic_mem1_[offset + 1u] = static_cast<uint8_t>((val >> 16u) & 0xFFu);
    synthetic_mem1_[offset + 2u] = static_cast<uint8_t>((val >> 8u) & 0xFFu);
    synthetic_mem1_[offset + 3u] = static_cast<uint8_t>(val & 0xFFu);
    ++total_mem1_writes_;
    return true;
}

std::string VjW7RuntimeLiveWiringHub::json_escape(std::string_view raw) {
    std::string out;
    out.reserve(raw.size() + 8u);
    for (char c : raw) {
        switch (c) {
        case '"':  out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n";  break;
        case '\r': out += "\\r";  break;
        case '\t': out += "\\t";  break;
        default:
            if (static_cast<unsigned char>(c) < 0x20u) {
                char buf[8]{};
                std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned int>(static_cast<unsigned char>(c)));
                out += buf;
            } else {
                out.push_back(c);
            }
            break;
        }
    }
    return out;
}

std::string VjW7RuntimeLiveWiringHub::export_mcp_live_snapshot_json() const {
    const uint32_t g_sys_base = resolve_g_sys_base();
    uint32_t g_sys_frame = 0u;
    uint32_t g_sys_vfx = 0u;
    (void)read_mem1_u32_be(g_sys_base + kW7GSysOffMainLoopFrame, g_sys_frame);
    (void)read_mem1_u32_be(g_sys_base + kW7GSysOffVfxActiveBitmask, g_sys_vfx);

    char hex_gsys[16]{};
    std::snprintf(hex_gsys, sizeof(hex_gsys), "0x%08X", g_sys_base);

    std::ostringstream oss;
    oss << "{"
        << "\"schema\":\"vj.w7.runtime_live_snapshot.v1\","
        << "\"game_id\":\"" << json_escape(cfg_.game_id) << "\","
        << "\"locale\":\"" << json_escape(cfg_.active_locale) << "\","
        << "\"booted\":" << (booted_ ? "true" : "false") << ","
        << "\"shutdown_completed\":" << (shutdown_completed_ ? "true" : "false") << ","
        << "\"using_synthetic_mem1\":" << (using_synthetic_mem1_ ? "true" : "false") << ","
        << "\"frames_stepped\":" << frames_stepped_ << ","
        << "\"vi_retrace_count\":" << vi_retrace_count_ << ","
        << "\"os_timebase_ticks\":" << os_timebase_ticks_ << ","
        << "\"total_hle_dispatches\":" << total_hle_dispatches_ << ","
        << "\"total_pad_injections\":" << total_pad_injections_ << ","
        << "\"g_sys_base\":\"" << hex_gsys << "\","
        << "\"g_sys_frame_counter\":" << g_sys_frame << ","
        << "\"vfx\":{"
        << "\"active_bitmask\":" << last_vfx_bitmask_ << ","
        << "\"mem1_bitmask\":" << g_sys_vfx << ","
        << "\"slow_frames\":" << slow_frames_ << ","
        << "\"mach_frames\":" << mach_frames_ << ","
        << "\"zoom_frames\":" << zoom_frames_
        << "},"
        << "\"port0\":{"
        << "\"held\":" << pads_[0].buttons_held << ","
        << "\"stick_x\":" << static_cast<int>(pads_[0].stick_x) << ","
        << "\"stick_y\":" << static_cast<int>(pads_[0].stick_y)
        << "},"
        << "\"registered_anchors\":" << anchors_.size() << ","
        << "\"bound_subsystems\":{"
        << "\"runtime_host\":" << (bindings_.runtime_host != nullptr ? "true" : "false") << ","
        << "\"master_hub\":" << (bindings_.master_hub != nullptr ? "true" : "false") << ","
        << "\"boot_pipeline\":" << (bindings_.boot_pipeline != nullptr ? "true" : "false") << ","
        << "\"hle_dispatcher\":" << (bindings_.hle_dispatcher != nullptr ? "true" : "false") << ","
        << "\"coordinator\":" << (bindings_.coordinator != nullptr ? "true" : "false") << ","
        << "\"mcp_server\":" << (bindings_.mcp_server != nullptr ? "true" : "false") << ","
        << "\"mcp_supervisor\":" << (bindings_.mcp_supervisor != nullptr ? "true" : "false")
        << "}"
        << "}";
    return oss.str();
}

bool VjW7RuntimeLiveWiringHub::shutdown_cleanly() {
    if (!booted_ || shutdown_completed_) {
        return false;
    }

    if (hooks_.on_shutdown_subsystems) {
        hooks_.on_shutdown_subsystems();
    }

    synthetic_mem1_.clear();
    synthetic_mem1_.shrink_to_fit();
    using_synthetic_mem1_ = false;
    pads_ = {};
    booted_ = false;
    shutdown_completed_ = true;
    ++shutdown_count_;
    return true;
}

W7RuntimeLiveMetrics VjW7RuntimeLiveWiringHub::metrics() const noexcept {
    W7RuntimeLiveMetrics m{};
    m.booted                  = booted_;
    m.shutdown_completed      = shutdown_completed_;
    m.using_synthetic_mem1    = using_synthetic_mem1_;
    m.frames_stepped          = frames_stepped_;
    m.total_hle_dispatches    = total_hle_dispatches_;
    m.total_pad_injections    = total_pad_injections_;
    m.total_mem1_reads        = total_mem1_reads_;
    m.total_mem1_writes       = total_mem1_writes_;
    m.slow_frames             = slow_frames_;
    m.mach_frames             = mach_frames_;
    m.zoom_frames             = zoom_frames_;
    m.registered_anchor_count = static_cast<uint32_t>(anchors_.size());
    m.last_vfx_bitmask        = last_vfx_bitmask_;
    m.last_os_timebase_ticks  = os_timebase_ticks_;
    m.cumulative_dt_ms        = cumulative_dt_ms_;
    m.shutdown_count          = shutdown_count_;
    return m;
}

const W7VerifiedMem1Anchor* VjW7RuntimeLiveWiringHub::find_anchor(std::string_view name) const noexcept {
    for (const auto& anchor : anchors_) {
        if (anchor.name == name) {
            return &anchor;
        }
    }
    return nullptr;
}

W7VirtualPadState VjW7RuntimeLiveWiringHub::pad_state(uint8_t port) const noexcept {
    if (port >= pads_.size()) {
        return W7VirtualPadState{};
    }
    return pads_[port];
}

} // namespace vj::runtime
