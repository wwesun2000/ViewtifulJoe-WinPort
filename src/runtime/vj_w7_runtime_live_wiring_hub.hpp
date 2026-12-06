#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Wave 7 Live VjRuntimeHost Master Wiring Hub
// Non-owning C++20 production coordinator connecting VjRuntimeHost,
// VjProdMasterIntegrationHub, VjProdRuntimeBootPipeline,
// VjProdPpcHleDispatcher, VjHostCoordinatorAdapter, McpStdioServer, and
// VjProdMcpLiveSessionSupervisor.
// Standalone C++20 (/std:c++20 /W4 /utf-8 clean), zero Win32 headers.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace vj::mcp {
class IMcpDebugTarget;
class McpStdioServer;
class VjProdMcpLiveSessionSupervisor;
} // namespace vj::mcp

namespace vj::runtime {

class VjRuntimeHost;
class VjProdMasterIntegrationHub;
class VjProdRuntimeBootPipeline;
class VjProdPpcHleDispatcher;
class VjHostCoordinatorAdapter;

// Verified GVFJ08 VFX bitmask flags (aligned with VjProdMasterIntegrationHub)
inline constexpr uint32_t kW7VfxNone = 0x00u;
inline constexpr uint32_t kW7VfxSlow = 0x01u;
inline constexpr uint32_t kW7VfxMach = 0x02u;
inline constexpr uint32_t kW7VfxZoom = 0x04u;

// GameCube PAD button bits aligned with re_anchors_phase4_gameplay.json & ProdMcpVfxScenarioConfig
inline constexpr uint16_t kW7PadBitZoom  = 0x0010u; // Z
inline constexpr uint16_t kW7PadBitMach  = 0x0020u; // R
inline constexpr uint16_t kW7PadBitSlow  = 0x0040u; // L
inline constexpr uint16_t kW7PadBitA     = 0x0100u; // A
inline constexpr uint16_t kW7PadBitStart = 0x1000u; // START

// Verified GVFJ08 MEM1 & Phase 4 gameplay anchor constants (re_anchors_phase4_gameplay.json)
inline constexpr uint32_t kW7Mem1CachedBase      = 0x80000000u;
inline constexpr uint32_t kW7Mem1CachedEnd       = 0x81800000u;
inline constexpr uint32_t kW7Mem1UncachedBase    = 0xC0000000u;
inline constexpr uint32_t kW7Mem1UncachedEnd     = 0xC1800000u;
inline constexpr uint32_t kW7TextStart           = 0x80003100u;
inline constexpr uint32_t kW7TextEnd             = 0x801F6760u;
inline constexpr uint32_t kW7ArenaLo             = 0x80340000u;
inline constexpr uint32_t kW7ArenaHi             = 0x817C0000u;
inline constexpr uint64_t kW7TicksPerFrame60     = 675000ull;

// Verified globals from re_data/re_anchors_phase4_gameplay.json
inline constexpr uint32_t kW7AnchorR13Sda1Base       = 0x80340440u;
inline constexpr uint32_t kW7AnchorR2Sda2Base        = 0x80350440u;
inline constexpr uint32_t kW7AnchorGSysPtrAddr       = 0x80338F90u;
inline constexpr uint32_t kW7AnchorGSysFlagsAddr     = 0x80338F94u;
inline constexpr uint32_t kW7AnchorGGxFifoBufAddr    = 0x80338FA4u;
inline constexpr uint32_t kW7AnchorGGxFifoObjAddr    = 0x80338FA8u;
inline constexpr uint32_t kW7AnchorGCardWorkPtrAddr  = 0x80338EE0u;
inline constexpr uint32_t kW7AnchorGTitleCtxPtrAddr  = 0x80339024u;
inline constexpr uint32_t kW7AnchorGTitleCtxBssAddr  = 0x8030C9A0u;
inline constexpr uint32_t kW7AnchorPort0HeldAddr     = 0x8026F7B4u;
inline constexpr uint32_t kW7AnchorPort0TrigAddr     = 0x8026F7B8u;
inline constexpr uint32_t kW7AnchorPort0ReleaseAddr  = 0x8026F7BCu;
inline constexpr uint32_t kW7AnchorPort0RepeatAddr   = 0x8026F7C0u;

// Verified g_sys offsets from re_data/re_anchors_phase4_gameplay.json
inline constexpr uint32_t kW7GSysOffViewportX        = 0x00A4u;
inline constexpr uint32_t kW7GSysOffViewportY        = 0x00A8u;
inline constexpr uint32_t kW7GSysOffViewportW        = 0x00ACu;
inline constexpr uint32_t kW7GSysOffViewportH        = 0x00B0u;
inline constexpr uint32_t kW7GSysOffMainLoopFrame    = 0x00B4u;
inline constexpr uint32_t kW7GSysOffXfbFrontPtr      = 0x00C4u;
inline constexpr uint32_t kW7GSysOffXfbBackPtr       = 0x00C8u;
inline constexpr uint32_t kW7GSysOffXfbActiveDrawPtr = 0x00CCu;
inline constexpr uint32_t kW7GSysOffLastViRetrace    = 0x00D0u;
inline constexpr uint32_t kW7GSysOffDifficultyFlags  = 0x00D4u;
inline constexpr uint32_t kW7GSysOffVfxActiveBitmask = 0x0AB8u;
inline constexpr uint32_t kW7GSysOffDisplayFadeState = 0x0CC4u;
inline constexpr uint32_t kW7GSysOffCached3dProjMtx  = 0x1A3Cu;
inline constexpr uint32_t kW7GSysOffCameraFovyDeg    = 0x1B8Cu;

// Verified soft-reset check constants from re_data/re_anchors_phase4_gameplay.json
inline constexpr uint32_t kW7SoftResetMask   = 0x28000000u;
inline constexpr uint32_t kW7SoftResetTarget = 0x08000000u;

struct W7VerifiedMem1Anchor {
    std::string name{};
    uint32_t    guest_vaddr = 0u;
    uint32_t    size_bytes  = 4u;
    std::string category{};
};

struct W7RuntimeSubsystemBindings {
    VjRuntimeHost*                           runtime_host    = nullptr;
    VjProdMasterIntegrationHub*              master_hub      = nullptr;
    VjProdRuntimeBootPipeline*               boot_pipeline   = nullptr;
    VjProdPpcHleDispatcher*                  hle_dispatcher  = nullptr;
    VjHostCoordinatorAdapter*                coordinator     = nullptr;
    vj::mcp::McpStdioServer*                 mcp_server      = nullptr;
    vj::mcp::VjProdMcpLiveSessionSupervisor* mcp_supervisor  = nullptr;
};

struct W7RuntimeExternalHooks {
    std::function<bool(const std::string& iso_path, std::string& out_error)>              on_boot_host;
    std::function<bool(uint64_t frame_index, uint32_t vfx_mask, double dt_ms)>            on_step_subsystems;
    std::function<uint32_t(uint64_t frame_index, uint32_t insn_budget)>                   on_dispatch_hle;
    std::function<bool(uint8_t port, uint16_t buttons, int8_t sx, int8_t sy)>             on_inject_pad;
    std::function<bool(uint32_t guest_vaddr, uint32_t& out_val)>                          on_read_mem1_u32_be;
    std::function<bool(uint32_t guest_vaddr, uint32_t val)>                               on_write_mem1_u32_be;
    std::function<void()>                                                                 on_shutdown_subsystems;
};

struct W7RuntimeWiringConfig {
    std::string game_id                       = "GVFJ08";
    std::string iso_path{};
    std::string active_locale                 = "zh_CN";
    uint32_t    mem1_base                     = kW7Mem1CachedBase;
    uint32_t    mem1_size                     = kW7Mem1CachedEnd - kW7Mem1CachedBase;
    uint32_t    text_start                    = kW7TextStart;
    uint32_t    text_end                      = kW7TextEnd;
    uint32_t    arena_lo                      = kW7ArenaLo;
    uint32_t    arena_hi                      = kW7ArenaHi;
    uint32_t    synthetic_g_sys_addr          = kW7ArenaLo;
    uint64_t    ticks_per_frame               = kW7TicksPerFrame60;
    uint32_t    insn_budget_per_frame         = 100000u;
    uint8_t     connected_port_mask           = 0x01u;
    bool        allow_synthetic_mem1_fallback = true;
    bool        headless                      = true;
    bool        register_phase4_anchors       = true;
};

struct W7VirtualPadState {
    uint16_t buttons_held    = 0u;
    uint16_t buttons_prev    = 0u;
    uint16_t buttons_trig    = 0u;
    uint16_t buttons_release = 0u;
    int8_t   stick_x         = 0;
    int8_t   stick_y         = 0;
};

struct W7RuntimeFrameOutcome {
    bool        ok                    = false;
    uint64_t    frame_index           = 0ull;
    double      dt_ms                 = 0.0;
    uint64_t    os_timebase_ticks     = 0ull;
    uint32_t    vi_retrace_count      = 0u;
    uint32_t    hle_hooks_dispatched  = 0u;
    uint32_t    active_vfx_bitmask    = kW7VfxNone;
    bool        slow_active           = false;
    bool        mach_active           = false;
    bool        zoom_active           = false;
    uint16_t    port0_buttons_held    = 0u;
    uint16_t    port0_buttons_trig    = 0u;
    uint16_t    port0_buttons_release = 0u;
    bool        soft_reset_requested  = false;
    std::string diagnostic{};
};

struct W7RuntimeLiveMetrics {
    bool     booted                  = false;
    bool     shutdown_completed      = false;
    bool     using_synthetic_mem1    = false;
    uint64_t frames_stepped          = 0ull;
    uint64_t total_hle_dispatches    = 0ull;
    uint64_t total_pad_injections    = 0ull;
    uint64_t total_mem1_reads        = 0ull;
    uint64_t total_mem1_writes       = 0ull;
    uint64_t slow_frames             = 0ull;
    uint64_t mach_frames             = 0ull;
    uint64_t zoom_frames             = 0ull;
    uint32_t registered_anchor_count = 0u;
    uint32_t last_vfx_bitmask        = kW7VfxNone;
    uint64_t last_os_timebase_ticks  = 0ull;
    double   cumulative_dt_ms        = 0.0;
    uint32_t shutdown_count          = 0u;
};

class VjW7RuntimeLiveWiringHub {
public:
    VjW7RuntimeLiveWiringHub() noexcept = default;
    ~VjW7RuntimeLiveWiringHub();

    VjW7RuntimeLiveWiringHub(const VjW7RuntimeLiveWiringHub&) = delete;
    VjW7RuntimeLiveWiringHub& operator=(const VjW7RuntimeLiveWiringHub&) = delete;

    // Non-owning subsystem bindings & optional callback hooks
    void set_subsystem_bindings(const W7RuntimeSubsystemBindings& bindings) noexcept;
    void set_external_hooks(W7RuntimeExternalHooks hooks);

    // Required Wave 7 Live Wiring API
    bool attach_and_boot(const W7RuntimeWiringConfig& cfg, std::string& out_error);
    W7RuntimeFrameOutcome step_unified_frame(uint64_t frame_index, double dt_ms);
    bool inject_virtual_pad(uint8_t port, uint16_t gc_buttons_mask, int8_t stick_x, int8_t stick_y);
    bool read_mem1_u32_be(uint32_t guest_vaddr, uint32_t& out_val) const noexcept;
    bool write_mem1_u32_be(uint32_t guest_vaddr, uint32_t val) noexcept;
    [[nodiscard]] std::string export_mcp_live_snapshot_json() const;
    bool shutdown_cleanly();

    // Inspection & anchor helpers
    [[nodiscard]] bool is_booted() const noexcept { return booted_; }
    [[nodiscard]] bool is_shutdown() const noexcept { return shutdown_completed_; }
    [[nodiscard]] const W7RuntimeWiringConfig& config() const noexcept { return cfg_; }
    [[nodiscard]] const W7RuntimeSubsystemBindings& bindings() const noexcept { return bindings_; }
    [[nodiscard]] W7RuntimeLiveMetrics metrics() const noexcept;
    [[nodiscard]] const std::vector<W7VerifiedMem1Anchor>& registered_anchors() const noexcept { return anchors_; }
    [[nodiscard]] const W7VerifiedMem1Anchor* find_anchor(std::string_view name) const noexcept;
    [[nodiscard]] W7VirtualPadState pad_state(uint8_t port) const noexcept;

    // Template helper for vj_main.cpp to wire concrete VjRuntimeHost + VjProdPpcHleDispatcher + VjHostCoordinatorAdapter
    template <typename RuntimeHostT>
    void wire_runtime_host_callbacks(RuntimeHostT& host) {
        bindings_.runtime_host = &host;
        hooks_.on_boot_host = [&host](const std::string& iso_path, std::string& err) -> bool {
            return host.mcp_boot(iso_path, err);
        };
        hooks_.on_read_mem1_u32_be = [&host](uint32_t va, uint32_t& out_val) -> bool {
            std::string err;
            return host.mcp_read_be_u32(va, out_val, err);
        };
        hooks_.on_write_mem1_u32_be = [&host](uint32_t va, uint32_t val) -> bool {
            std::string err;
            return host.mcp_write_be_u32(va, val, err);
        };
    }

private:
    [[nodiscard]] bool translate_mem1_offset(uint32_t guest_vaddr, size_t& out_offset) const noexcept;
    void register_verified_phase4_anchors();
    void initialize_synthetic_mem1();
    [[nodiscard]] uint32_t resolve_g_sys_base() const noexcept;
    [[nodiscard]] static std::string json_escape(std::string_view raw);

    W7RuntimeWiringConfig              cfg_{};
    W7RuntimeSubsystemBindings         bindings_{};
    W7RuntimeExternalHooks             hooks_{};

    bool                               booted_                 = false;
    bool                               shutdown_completed_     = false;
    bool                               using_synthetic_mem1_   = false;
    std::vector<uint8_t>               synthetic_mem1_{};
    std::vector<W7VerifiedMem1Anchor>  anchors_{};
    std::array<W7VirtualPadState, 4u>  pads_{};

    uint64_t                           frames_stepped_         = 0ull;
    uint32_t                           vi_retrace_count_       = 0u;
    uint64_t                           os_timebase_ticks_      = 0ull;
    uint64_t                           total_hle_dispatches_   = 0ull;
    uint64_t                           total_pad_injections_   = 0ull;
    mutable uint64_t                   total_mem1_reads_       = 0ull;
    uint64_t                           total_mem1_writes_      = 0ull;
    uint64_t                           slow_frames_            = 0ull;
    uint64_t                           mach_frames_            = 0ull;
    uint64_t                           zoom_frames_            = 0ull;
    uint32_t                           last_vfx_bitmask_       = kW7VfxNone;
    double                             cumulative_dt_ms_       = 0.0;
    uint32_t                           shutdown_count_         = 0u;
};

} // namespace vj::runtime
