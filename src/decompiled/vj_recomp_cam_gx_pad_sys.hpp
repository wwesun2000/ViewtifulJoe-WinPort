#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Wave 7 DOL .text PPC Recompilation Block 2:
// Camera 3D/2D Widescreen, GX Projection/Scissor/FIFO & SI PAD/Rumble Hooks
// Registers 24 verified GVFJ08 Rev 0 entry points present verbatim in
// re_data/vj_text_symbols.json, re_data/vj_sdk_matches.json, and
// re_data/re_anchors_phase4_gameplay.json inside [0x80003100, 0x801F6760).
// Standalone C++20 (/std:c++20 /W4 /utf-8 clean), zero Win32 headers.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>

#include "decompiled/vj_decomp_abi_types.hpp"
#include "decompiled/vj_decomp_dispatch_registry.hpp"
#include "runtime/vj_ppc_runtime.hpp"

namespace vj::decompiled {

namespace recomp_cam_gx_pad_addrs {

inline constexpr uint32_t kTextStart           = 0x80003100u;
inline constexpr uint32_t kTextEnd             = 0x801F6760u;

// Verified MTX / Camera entry points
inline constexpr uint32_t kSdkPSMTXIdentity    = 0x801C8078u;
inline constexpr uint32_t kSdkPSMTXTrans       = 0x801C83D8u;
inline constexpr uint32_t kSdkPSMTXScale       = 0x801C840Cu;
inline constexpr uint32_t kSdkCMtxPerspective  = 0x801C87D8u;
inline constexpr uint32_t kSdkCMtxOrtho        = 0x801C88A8u;
inline constexpr uint32_t kFnPrimary3dPersp    = 0x80003E6Cu;
inline constexpr uint32_t kFnLightTexPersp     = 0x801A8D68u;

// Verified GX Projection / Viewport / Scissor / Copy / FIFO entry points
inline constexpr uint32_t kSdkGXFlush          = 0x801E9C64u;
inline constexpr uint32_t kSdkGXDrawDone       = 0x801E9F9Cu;
inline constexpr uint32_t kSdkGXSetTexCopySrc  = 0x801EA7D4u;
inline constexpr uint32_t kSdkGXSetTexCopyDst  = 0x801EA8A0u;
inline constexpr uint32_t kSdkGXCopyDisp       = 0x801EADF8u;
inline constexpr uint32_t kSdkGXCopyTex        = 0x801EAF54u;
inline constexpr uint32_t kSdkGXSetProjection  = 0x801EDB50u;
inline constexpr uint32_t kSdkGXSetViewport    = 0x801EDFB4u;
inline constexpr uint32_t kSdkGXSetScissor     = 0x801EE010u;
inline constexpr uint32_t kFnGxFrameBeginVp    = 0x800E272Cu;

// Verified SI PAD / Rumble entry points
inline constexpr uint32_t kSdkPADClamp         = 0x801CEF78u;
inline constexpr uint32_t kSdkPADInit          = 0x801CFAF0u;
inline constexpr uint32_t kSdkPADRead          = 0x801CFD08u;
inline constexpr uint32_t kSdkPADControlMotor  = 0x801D00D4u;
inline constexpr uint32_t kFnPadInitWrapper    = 0x800F9404u;
inline constexpr uint32_t kFnPadPollAndProcess = 0x800F944Cu;
inline constexpr uint32_t kFnPadRumbleUpdate   = 0x800F9A00u;

} // namespace recomp_cam_gx_pad_addrs

enum class RecompAspectMode : uint8_t {
    Classic43     = 0u,
    Widescreen169 = 1u,
    Ultrawide219  = 2u
};

struct RecompCamGxPadSymbolDesc {
    uint32_t    ppc_va;
    const char* symbol_name;
    const char* handler_label;
};

struct RecompCamGxPadRegistrationSummary {
    bool     manifest_loaded      = false;
    size_t   symbols_loaded       = 0u;
    size_t   handlers_registered  = 0u;
    size_t   handlers_failed      = 0u;
    uint32_t rejected_non_entry   = 0u;
    uint32_t rejected_out_of_text = 0u;
};

struct RecompGxScissorRect {
    uint32_t x = 0u;
    uint32_t y = 0u;
    uint32_t w = 640u;
    uint32_t h = 480u;
};

struct RecompPadPortInput {
    uint16_t raw_buttons = 0u;
    int8_t   stick_x     = 0;
    int8_t   stick_y     = 0;
    uint8_t  trigger_l   = 0u;
    uint8_t  trigger_r   = 0u;
    uint32_t rumble_cmd  = 0u; // 0=stop, 1=rumble, 2=stop_hard
};

struct RecompCamGxPadContext {
    vj::runtime::Memory*     mem = nullptr;
    vj::runtime::PPCContext* cpu = nullptr;

    RecompAspectMode aspect_mode       = RecompAspectMode::Widescreen169;
    bool             fmv_43_locked     = false;
    uint32_t         g_sys_default_va  = 0x80340000u;
    uint32_t         max_fb_width      = 640u;
    uint32_t         max_fb_height     = 480u;

    // Active GX state snapshots
    BeMtx44             last_proj_mtx{};
    uint32_t            last_proj_type       = 0u; // 0=Perspective, 1=Ortho
    RecompGxScissorRect active_scissor{};
    std::array<float, 6> active_viewport{0.0f, 0.0f, 640.0f, 480.0f, 0.0f, 1.0f};
    uint32_t            last_tex_copy_dest   = 0u;
    uint32_t            gx_flush_count       = 0u;
    uint32_t            gx_draw_done_count   = 0u;
    uint32_t            gx_copy_tex_count    = 0u;
    uint32_t            gx_copy_disp_count   = 0u;

    // Active SI PAD state
    bool                               pad_initialized = false;
    std::array<RecompPadPortInput, 4u> host_pads{};
    uint16_t                           port0_prev_held = 0u;
    uint32_t                           port0_repeat_ticks = 0u;
    uint32_t                           rumble_updates  = 0u;

    [[nodiscard]] float target_aspect_ratio() const noexcept {
        if (fmv_43_locked || aspect_mode == RecompAspectMode::Classic43) {
            return 4.0f / 3.0f;
        }
        if (aspect_mode == RecompAspectMode::Ultrawide219) {
            return 21.0f / 9.0f;
        }
        return 16.0f / 9.0f;
    }

    void reset_state() noexcept;
};

// Endian-safe BeMtx44 / BeMtx34 helpers directly backed by vj::runtime::Memory
[[nodiscard]] bool read_be_mtx44(const vj::runtime::Memory& mem, uint32_t vaddr, BeMtx44& out) noexcept;
[[nodiscard]] bool write_be_mtx44(vj::runtime::Memory& mem, uint32_t vaddr, const BeMtx44& mtx);
[[nodiscard]] bool read_be_mtx34(const vj::runtime::Memory& mem, uint32_t vaddr, BeMtx34& out) noexcept;
[[nodiscard]] bool write_be_mtx34(vj::runtime::Memory& mem, uint32_t vaddr, const BeMtx34& mtx);

// Direct lifted handlers (LiftedDispatchFn ABI)
int32_t recomp_ps_mtx_identity(void* user_ctx, uint32_t dst_va, uint32_t) noexcept;
int32_t recomp_ps_mtx_trans(void* user_ctx, uint32_t dst_va, uint32_t) noexcept;
int32_t recomp_ps_mtx_scale(void* user_ctx, uint32_t dst_va, uint32_t) noexcept;
int32_t recomp_c_mtx_perspective(void* user_ctx, uint32_t dst_va, uint32_t) noexcept;
int32_t recomp_c_mtx_ortho(void* user_ctx, uint32_t dst_va, uint32_t) noexcept;
int32_t recomp_primary_3d_persp(void* user_ctx, uint32_t, uint32_t) noexcept;
int32_t recomp_light_tex_persp(void* user_ctx, uint32_t, uint32_t) noexcept;

int32_t recomp_gx_flush(void* user_ctx, uint32_t, uint32_t) noexcept;
int32_t recomp_gx_draw_done(void* user_ctx, uint32_t, uint32_t) noexcept;
int32_t recomp_gx_set_tex_copy_src(void* user_ctx, uint32_t left_top, uint32_t wh) noexcept;
int32_t recomp_gx_set_tex_copy_dst(void* user_ctx, uint32_t wh, uint32_t fmt) noexcept;
int32_t recomp_gx_copy_disp(void* user_ctx, uint32_t dest_va, uint32_t clear_flag) noexcept;
int32_t recomp_gx_copy_tex(void* user_ctx, uint32_t dest_va, uint32_t clear_flag) noexcept;
int32_t recomp_gx_set_projection(void* user_ctx, uint32_t mtx_va, uint32_t proj_type) noexcept;
int32_t recomp_gx_set_viewport(void* user_ctx, uint32_t, uint32_t) noexcept;
int32_t recomp_gx_set_scissor(void* user_ctx, uint32_t x, uint32_t y) noexcept;
int32_t recomp_gx_frame_begin_vp(void* user_ctx, uint32_t, uint32_t) noexcept;

int32_t recomp_pad_clamp(void* user_ctx, uint32_t status_va, uint32_t) noexcept;
int32_t recomp_pad_init(void* user_ctx, uint32_t, uint32_t) noexcept;
int32_t recomp_pad_read(void* user_ctx, uint32_t status_va, uint32_t) noexcept;
int32_t recomp_pad_control_motor(void* user_ctx, uint32_t chan, uint32_t cmd) noexcept;
int32_t recomp_pad_init_wrapper(void* user_ctx, uint32_t, uint32_t) noexcept;
int32_t recomp_pad_poll_and_process(void* user_ctx, uint32_t, uint32_t) noexcept;
int32_t recomp_pad_rumble_update(void* user_ctx, uint32_t chan, uint32_t cmd) noexcept;

[[nodiscard]] const RecompCamGxPadSymbolDesc* recomp_cam_gx_pad_table(size_t& out_count) noexcept;

[[nodiscard]] RecompCamGxPadRegistrationSummary register_recomp_cam_gx_pad_sys(
    DecompDispatchRegistry& reg,
    const std::filesystem::path& symbols_json_path
);

} // namespace vj::decompiled
