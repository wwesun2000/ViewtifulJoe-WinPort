#include "vj_recomp_cam_gx_pad_sys.hpp"

#include <algorithm>
#include <cmath>

namespace vj::decompiled {

namespace {

constexpr float kPi        = 3.14159265358979323846f;
constexpr float kBase43    = 4.0f / 3.0f;

struct CamGxPadBinding {
    RecompCamGxPadSymbolDesc desc;
    LiftedDispatchFn         fn;
};

constexpr std::array<CamGxPadBinding, 24u> kCamGxPadBindings{{
    {{recomp_cam_gx_pad_addrs::kSdkPSMTXIdentity,    "PSMTXIdentity",    "recomp_ps_mtx_identity"},      &recomp_ps_mtx_identity},
    {{recomp_cam_gx_pad_addrs::kSdkPSMTXTrans,       "PSMTXTrans",       "recomp_ps_mtx_trans"},         &recomp_ps_mtx_trans},
    {{recomp_cam_gx_pad_addrs::kSdkPSMTXScale,       "PSMTXScale",       "recomp_ps_mtx_scale"},         &recomp_ps_mtx_scale},
    {{recomp_cam_gx_pad_addrs::kSdkCMtxPerspective,  "C_MTXPerspective", "recomp_c_mtx_perspective"},    &recomp_c_mtx_perspective},
    {{recomp_cam_gx_pad_addrs::kSdkCMtxOrtho,        "C_MTXOrtho",       "recomp_c_mtx_ortho"},          &recomp_c_mtx_ortho},
    {{recomp_cam_gx_pad_addrs::kFnPrimary3dPersp,    "sub_80003E6C",     "recomp_primary_3d_persp"},     &recomp_primary_3d_persp},
    {{recomp_cam_gx_pad_addrs::kFnLightTexPersp,     "sub_801A8D68",     "recomp_light_tex_persp"},      &recomp_light_tex_persp},
    {{recomp_cam_gx_pad_addrs::kSdkGXFlush,          "GXFlush",          "recomp_gx_flush"},             &recomp_gx_flush},
    {{recomp_cam_gx_pad_addrs::kSdkGXDrawDone,       "GXDrawDone",       "recomp_gx_draw_done"},         &recomp_gx_draw_done},
    {{recomp_cam_gx_pad_addrs::kSdkGXSetTexCopySrc,  "GXSetTexCopySrc",  "recomp_gx_set_tex_copy_src"},  &recomp_gx_set_tex_copy_src},
    {{recomp_cam_gx_pad_addrs::kSdkGXSetTexCopyDst,  "GXSetTexCopyDst",  "recomp_gx_set_tex_copy_dst"},  &recomp_gx_set_tex_copy_dst},
    {{recomp_cam_gx_pad_addrs::kSdkGXCopyDisp,       "GXCopyDisp",       "recomp_gx_copy_disp"},         &recomp_gx_copy_disp},
    {{recomp_cam_gx_pad_addrs::kSdkGXCopyTex,        "GXCopyTex",        "recomp_gx_copy_tex"},          &recomp_gx_copy_tex},
    {{recomp_cam_gx_pad_addrs::kSdkGXSetProjection,  "GXSetProjection",  "recomp_gx_set_projection"},    &recomp_gx_set_projection},
    {{recomp_cam_gx_pad_addrs::kSdkGXSetViewport,    "GXSetViewport",    "recomp_gx_set_viewport"},      &recomp_gx_set_viewport},
    {{recomp_cam_gx_pad_addrs::kSdkGXSetScissor,     "GXSetScissor",     "recomp_gx_set_scissor"},       &recomp_gx_set_scissor},
    {{recomp_cam_gx_pad_addrs::kFnGxFrameBeginVp,    "sub_800E272C",     "recomp_gx_frame_begin_vp"},    &recomp_gx_frame_begin_vp},
    {{recomp_cam_gx_pad_addrs::kSdkPADClamp,         "PADClamp",         "recomp_pad_clamp"},            &recomp_pad_clamp},
    {{recomp_cam_gx_pad_addrs::kSdkPADInit,          "PADInit",          "recomp_pad_init"},             &recomp_pad_init},
    {{recomp_cam_gx_pad_addrs::kSdkPADRead,          "PADRead",          "recomp_pad_read"},             &recomp_pad_read},
    {{recomp_cam_gx_pad_addrs::kSdkPADControlMotor,  "PADControlMotor",  "recomp_pad_control_motor"},    &recomp_pad_control_motor},
    {{recomp_cam_gx_pad_addrs::kFnPadInitWrapper,    "sub_800F9404",     "recomp_pad_init_wrapper"},     &recomp_pad_init_wrapper},
    {{recomp_cam_gx_pad_addrs::kFnPadPollAndProcess, "sub_800F944C",     "recomp_pad_poll_and_process"}, &recomp_pad_poll_and_process},
    {{recomp_cam_gx_pad_addrs::kFnPadRumbleUpdate,   "sub_800F9A00",     "recomp_pad_rumble_update"},    &recomp_pad_rumble_update}
}};

constexpr std::array<RecompCamGxPadSymbolDesc, 24u> kCamGxPadSymbols{{
    kCamGxPadBindings[0].desc,  kCamGxPadBindings[1].desc,  kCamGxPadBindings[2].desc,  kCamGxPadBindings[3].desc,
    kCamGxPadBindings[4].desc,  kCamGxPadBindings[5].desc,  kCamGxPadBindings[6].desc,  kCamGxPadBindings[7].desc,
    kCamGxPadBindings[8].desc,  kCamGxPadBindings[9].desc,  kCamGxPadBindings[10].desc, kCamGxPadBindings[11].desc,
    kCamGxPadBindings[12].desc, kCamGxPadBindings[13].desc, kCamGxPadBindings[14].desc, kCamGxPadBindings[15].desc,
    kCamGxPadBindings[16].desc, kCamGxPadBindings[17].desc, kCamGxPadBindings[18].desc, kCamGxPadBindings[19].desc,
    kCamGxPadBindings[20].desc, kCamGxPadBindings[21].desc, kCamGxPadBindings[22].desc, kCamGxPadBindings[23].desc
}};

RecompCamGxPadContext* as_ctx(void* p) noexcept {
    return static_cast<RecompCamGxPadContext*>(p);
}

void complete_ret(RecompCamGxPadContext* ctx, uint32_t r3_val) noexcept {
    if (ctx != nullptr && ctx->cpu != nullptr) {
        ctx->cpu->r[3] = r3_val;
        if (ctx->cpu->lr != 0u) {
            ctx->cpu->pc = ctx->cpu->lr;
        }
    }
}

uint32_t resolve_g_sys_va(RecompCamGxPadContext* ctx) noexcept {
    if (ctx == nullptr || ctx->mem == nullptr) return 0u;
    uint32_t ptr = ctx->mem->read_u32(abi_anchors::kGSysPtrAddr);
    if (ptr < vj::runtime::kGcRamBase || ptr >= (vj::runtime::kGcRamBase + vj::runtime::kGcRamSize - 0x2000u)) {
        ptr = ctx->g_sys_default_va;
        (void)ctx->mem->write_u32(abi_anchors::kGSysPtrAddr, ptr);
    }
    return ptr;
}

} // namespace

void RecompCamGxPadContext::reset_state() noexcept {
    last_proj_mtx      = BeMtx44{};
    last_proj_type     = 0u;
    active_scissor     = RecompGxScissorRect{0u, 0u, max_fb_width, max_fb_height};
    active_viewport    = {0.0f, 0.0f, static_cast<float>(max_fb_width), static_cast<float>(max_fb_height), 0.0f, 1.0f};
    last_tex_copy_dest = 0u;
    gx_flush_count     = 0u;
    gx_draw_done_count = 0u;
    gx_copy_tex_count  = 0u;
    gx_copy_disp_count = 0u;
    pad_initialized    = false;
    host_pads          = {};
    port0_prev_held    = 0u;
    port0_repeat_ticks = 0u;
    rumble_updates     = 0u;
}

bool read_be_mtx44(const vj::runtime::Memory& mem, uint32_t vaddr, BeMtx44& out) noexcept {
    if (!mem.is_valid_range(vaddr, BeMtx44::kByteSize)) {
        return false;
    }
    for (size_t r = 0u; r < 4u; ++r) {
        for (size_t c = 0u; c < 4u; ++c) {
            out.m[r][c] = mem.read_f32(vaddr + static_cast<uint32_t>((r * 4u + c) * 4u));
        }
    }
    return true;
}

bool write_be_mtx44(vj::runtime::Memory& mem, uint32_t vaddr, const BeMtx44& mtx) {
    if (!mem.is_valid_range(vaddr, BeMtx44::kByteSize)) {
        return false;
    }
    for (size_t r = 0u; r < 4u; ++r) {
        for (size_t c = 0u; c < 4u; ++c) {
            if (!mem.write_f32(vaddr + static_cast<uint32_t>((r * 4u + c) * 4u), mtx.m[r][c])) {
                return false;
            }
        }
    }
    return true;
}

bool read_be_mtx34(const vj::runtime::Memory& mem, uint32_t vaddr, BeMtx34& out) noexcept {
    if (!mem.is_valid_range(vaddr, BeMtx34::kByteSize)) {
        return false;
    }
    for (size_t r = 0u; r < 3u; ++r) {
        for (size_t c = 0u; c < 4u; ++c) {
            out.m[r][c] = mem.read_f32(vaddr + static_cast<uint32_t>((r * 4u + c) * 4u));
        }
    }
    return true;
}

bool write_be_mtx34(vj::runtime::Memory& mem, uint32_t vaddr, const BeMtx34& mtx) {
    if (!mem.is_valid_range(vaddr, BeMtx34::kByteSize)) {
        return false;
    }
    for (size_t r = 0u; r < 3u; ++r) {
        for (size_t c = 0u; c < 4u; ++c) {
            if (!mem.write_f32(vaddr + static_cast<uint32_t>((r * 4u + c) * 4u), mtx.m[r][c])) {
                return false;
            }
        }
    }
    return true;
}

int32_t recomp_ps_mtx_identity(void* user_ctx, uint32_t dst_va, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr || ctx->mem == nullptr) return -1;
    BeMtx34 m{};
    m.m[0][0] = 1.0f; m.m[1][1] = 1.0f; m.m[2][2] = 1.0f;
    const bool ok = write_be_mtx34(*ctx->mem, dst_va, m);
    complete_ret(ctx, ok ? 1u : 0u);
    return ok ? 1 : -1;
}

int32_t recomp_ps_mtx_trans(void* user_ctx, uint32_t dst_va, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr || ctx->mem == nullptr || ctx->cpu == nullptr) return -1;
    BeMtx34 m{};
    m.m[0][0] = 1.0f; m.m[1][1] = 1.0f; m.m[2][2] = 1.0f;
    m.m[0][3] = static_cast<float>(ctx->cpu->f[1]);
    m.m[1][3] = static_cast<float>(ctx->cpu->f[2]);
    m.m[2][3] = static_cast<float>(ctx->cpu->f[3]);
    const bool ok = write_be_mtx34(*ctx->mem, dst_va, m);
    complete_ret(ctx, ok ? 1u : 0u);
    return ok ? 1 : -1;
}

int32_t recomp_ps_mtx_scale(void* user_ctx, uint32_t dst_va, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr || ctx->mem == nullptr || ctx->cpu == nullptr) return -1;
    BeMtx34 m{};
    m.m[0][0] = static_cast<float>(ctx->cpu->f[1]);
    m.m[1][1] = static_cast<float>(ctx->cpu->f[2]);
    m.m[2][2] = static_cast<float>(ctx->cpu->f[3]);
    const bool ok = write_be_mtx34(*ctx->mem, dst_va, m);
    complete_ret(ctx, ok ? 1u : 0u);
    return ok ? 1 : -1;
}

int32_t recomp_c_mtx_perspective(void* user_ctx, uint32_t dst_va, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr || ctx->mem == nullptr || ctx->cpu == nullptr) return -1;

    // Dolphin C_MTXPerspective(Mtx44 m, f32 fovy, f32 aspect, f32 n, f32 f)
    const float fovy   = (ctx->cpu->f[1] > 1.0) ? static_cast<float>(ctx->cpu->f[1]) : 45.0f;
    const float src_ar = (ctx->cpu->f[2] > 0.1) ? static_cast<float>(ctx->cpu->f[2]) : kBase43;
    const float znear  = (ctx->cpu->f[3] > 0.0) ? static_cast<float>(ctx->cpu->f[3]) : 1.0f;
    const float zfar   = (ctx->cpu->f[4] > znear) ? static_cast<float>(ctx->cpu->f[4]) : 100000.0f;

    const float half_rad = (fovy * 0.5f) * (kPi / 180.0f);
    const float cot = 1.0f / std::tan(half_rad);
    const float expand = ctx->target_aspect_ratio() / kBase43;
    const float x_scale = (cot / src_ar) / expand;

    BeMtx44 m{};
    m.m[0][0] = x_scale;
    m.m[1][1] = cot;
    m.m[2][2] = -znear / (zfar - znear);
    m.m[2][3] = -(zfar * znear) / (zfar - znear);
    m.m[3][2] = -1.0f;

    const bool ok = write_be_mtx44(*ctx->mem, dst_va, m);
    if (ok) {
        ctx->last_proj_mtx  = m;
        ctx->last_proj_type = 0u;
    }
    complete_ret(ctx, ok ? 1u : 0u);
    return ok ? 1 : -1;
}

int32_t recomp_c_mtx_ortho(void* user_ctx, uint32_t dst_va, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr || ctx->mem == nullptr || ctx->cpu == nullptr) return -1;

    // Dolphin C_MTXOrtho(Mtx44 m, f32 t, f32 b, f32 l, f32 r, f32 n, f32 f)
    const float top    = static_cast<float>(ctx->cpu->f[1]);
    const float bottom = (ctx->cpu->f[2] != ctx->cpu->f[1]) ? static_cast<float>(ctx->cpu->f[2]) : 480.0f;
    float left         = static_cast<float>(ctx->cpu->f[3]);
    float right        = (ctx->cpu->f[4] != ctx->cpu->f[3]) ? static_cast<float>(ctx->cpu->f[4]) : 640.0f;
    const float znear  = static_cast<float>(ctx->cpu->f[5]);
    const float zfar   = (ctx->cpu->f[6] != ctx->cpu->f[5]) ? static_cast<float>(ctx->cpu->f[6]) : -100.0f;

    // Symmetrically expand 2D ortho horizontal span around center so HUD/portraits stay unstretched
    const float expand = ctx->target_aspect_ratio() / kBase43;
    const float span_x = right - left;
    const float center = (left + right) * 0.5f;
    const float half_w = (span_x * expand) * 0.5f;
    left  = center - half_w;
    right = center + half_w;

    BeMtx44 m{};
    m.m[0][0] = 2.0f / (right - left);
    m.m[0][3] = -(right + left) / (right - left);
    m.m[1][1] = 2.0f / (top - bottom);
    m.m[1][3] = -(top + bottom) / (top - bottom);
    m.m[2][2] = -1.0f / (zfar - znear);
    m.m[2][3] = -zfar / (zfar - znear);
    m.m[3][3] = 1.0f;

    const bool ok = write_be_mtx44(*ctx->mem, dst_va, m);
    if (ok) {
        ctx->last_proj_mtx  = m;
        ctx->last_proj_type = 1u;
    }
    complete_ret(ctx, ok ? 1u : 0u);
    return ok ? 1 : -1;
}

int32_t recomp_primary_3d_persp(void* user_ctx, uint32_t, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr || ctx->mem == nullptr || ctx->cpu == nullptr) return -1;
    const uint32_t g_sys = resolve_g_sys_va(ctx);
    float fovy = ctx->mem->read_f32(g_sys + GSysView::kOffCameraFovyDeg);
    if (!std::isfinite(fovy) || fovy < 5.0f || fovy > 150.0f) {
        fovy = 45.0f;
        (void)ctx->mem->write_f32(g_sys + GSysView::kOffCameraFovyDeg, fovy);
    }
    ctx->cpu->f[1] = static_cast<double>(fovy);
    ctx->cpu->f[2] = static_cast<double>(kBase43);
    ctx->cpu->f[3] = 1.0;
    ctx->cpu->f[4] = 100000.0;
    return recomp_c_mtx_perspective(user_ctx, g_sys + GSysView::kOffCached3dProjMtx, 0u);
}

int32_t recomp_light_tex_persp(void* user_ctx, uint32_t dst_va, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr || ctx->mem == nullptr) return -1;
    const uint32_t target = (dst_va != 0u) ? dst_va : (resolve_g_sys_va(ctx) + GSysView::kOffCached3dProjMtx);
    return recomp_c_mtx_perspective(user_ctx, target, 0u);
}

int32_t recomp_gx_flush(void* user_ctx, uint32_t, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    ++ctx->gx_flush_count;
    complete_ret(ctx, ctx->gx_flush_count);
    return static_cast<int32_t>(ctx->gx_flush_count);
}

int32_t recomp_gx_draw_done(void* user_ctx, uint32_t, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    ++ctx->gx_draw_done_count;
    complete_ret(ctx, ctx->gx_draw_done_count);
    return static_cast<int32_t>(ctx->gx_draw_done_count);
}

int32_t recomp_gx_set_tex_copy_src(void* user_ctx, uint32_t, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    complete_ret(ctx, 1u);
    return 1;
}

int32_t recomp_gx_set_tex_copy_dst(void* user_ctx, uint32_t, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    complete_ret(ctx, 1u);
    return 1;
}

int32_t recomp_gx_copy_disp(void* user_ctx, uint32_t dest_va, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    ++ctx->gx_copy_disp_count;
    if (ctx->mem != nullptr && dest_va != 0u) {
        const uint32_t g_sys = resolve_g_sys_va(ctx);
        (void)ctx->mem->write_u32(g_sys + GSysView::kOffXfbActiveDrawPtr, dest_va);
    }
    complete_ret(ctx, ctx->gx_copy_disp_count);
    return static_cast<int32_t>(ctx->gx_copy_disp_count);
}

int32_t recomp_gx_copy_tex(void* user_ctx, uint32_t dest_va, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    ++ctx->gx_copy_tex_count;
    ctx->last_tex_copy_dest = dest_va;
    complete_ret(ctx, ctx->gx_copy_tex_count);
    return static_cast<int32_t>(ctx->gx_copy_tex_count);
}

int32_t recomp_gx_set_projection(void* user_ctx, uint32_t mtx_va, uint32_t proj_type) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr || ctx->mem == nullptr) return -1;
    BeMtx44 m{};
    if (!read_be_mtx44(*ctx->mem, mtx_va, m)) {
        complete_ret(ctx, 0u);
        return -1;
    }
    ctx->last_proj_mtx  = m;
    ctx->last_proj_type = proj_type;
    complete_ret(ctx, 1u);
    return 1;
}

int32_t recomp_gx_set_viewport(void* user_ctx, uint32_t, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr || ctx->cpu == nullptr) return -1;
    ctx->active_viewport[0] = static_cast<float>(ctx->cpu->f[1]);
    ctx->active_viewport[1] = static_cast<float>(ctx->cpu->f[2]);
    ctx->active_viewport[2] = (ctx->cpu->f[3] > 0.0) ? static_cast<float>(ctx->cpu->f[3]) : static_cast<float>(ctx->max_fb_width);
    ctx->active_viewport[3] = (ctx->cpu->f[4] > 0.0) ? static_cast<float>(ctx->cpu->f[4]) : static_cast<float>(ctx->max_fb_height);
    ctx->active_viewport[4] = static_cast<float>(ctx->cpu->f[5]);
    ctx->active_viewport[5] = static_cast<float>(ctx->cpu->f[6]);
    complete_ret(ctx, 1u);
    return 1;
}

int32_t recomp_gx_set_scissor(void* user_ctx, uint32_t x, uint32_t y) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr || ctx->cpu == nullptr) return -1;
    const uint32_t w = (ctx->cpu->r[5] > 0u) ? ctx->cpu->r[5] : ctx->max_fb_width;
    const uint32_t h = (ctx->cpu->r[6] > 0u) ? ctx->cpu->r[6] : ctx->max_fb_height;
    const uint32_t cx = std::min(x, ctx->max_fb_width);
    const uint32_t cy = std::min(y, ctx->max_fb_height);
    const uint32_t cw = std::min(w, ctx->max_fb_width - cx);
    const uint32_t ch = std::min(h, ctx->max_fb_height - cy);
    ctx->active_scissor = RecompGxScissorRect{cx, cy, cw, ch};
    complete_ret(ctx, 1u);
    return 1;
}

int32_t recomp_gx_frame_begin_vp(void* user_ctx, uint32_t, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr || ctx->mem == nullptr) return -1;
    const uint32_t g_sys = resolve_g_sys_va(ctx);
    (void)ctx->mem->write_u32(g_sys + GSysView::kOffViewportX, ctx->active_scissor.x);
    (void)ctx->mem->write_u32(g_sys + GSysView::kOffViewportY, ctx->active_scissor.y);
    (void)ctx->mem->write_u32(g_sys + GSysView::kOffViewportW, ctx->active_scissor.w);
    (void)ctx->mem->write_u32(g_sys + GSysView::kOffViewportH, ctx->active_scissor.h);
    complete_ret(ctx, 1u);
    return 1;
}

int32_t recomp_pad_clamp(void* user_ctx, uint32_t, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    for (auto& p : ctx->host_pads) {
        p.stick_x = static_cast<int8_t>(std::clamp<int>(p.stick_x, -100, 100));
        p.stick_y = static_cast<int8_t>(std::clamp<int>(p.stick_y, -100, 100));
    }
    complete_ret(ctx, 1u);
    return 1;
}

int32_t recomp_pad_init(void* user_ctx, uint32_t, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    ctx->pad_initialized = true;
    complete_ret(ctx, 1u);
    return 1;
}

int32_t recomp_pad_read(void* user_ctx, uint32_t status_va, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr || ctx->mem == nullptr) return -1;
    const uint32_t base = (status_va != 0u) ? status_va : 0x802C6EF4u;
    if (ctx->mem->is_valid_range(base, 48u)) {
        for (uint32_t i = 0u; i < 4u; ++i) {
            const uint32_t slot = base + i * 12u;
            (void)ctx->mem->write_u16(slot + 0u, ctx->host_pads[i].raw_buttons);
            (void)ctx->mem->write_u8(slot + 2u, static_cast<uint8_t>(ctx->host_pads[i].stick_x));
            (void)ctx->mem->write_u8(slot + 3u, static_cast<uint8_t>(ctx->host_pads[i].stick_y));
            (void)ctx->mem->write_u8(slot + 6u, ctx->host_pads[i].trigger_l);
            (void)ctx->mem->write_u8(slot + 7u, ctx->host_pads[i].trigger_r);
            (void)ctx->mem->write_u8(slot + 10u, 0u); // PAD_ERR_NONE
        }
    }
    complete_ret(ctx, 1u);
    return 1;
}

int32_t recomp_pad_control_motor(void* user_ctx, uint32_t chan, uint32_t cmd) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr || chan >= 4u) return -1;
    ctx->host_pads[chan].rumble_cmd = cmd;
    ++ctx->rumble_updates;
    complete_ret(ctx, cmd);
    return static_cast<int32_t>(cmd);
}

int32_t recomp_pad_init_wrapper(void* user_ctx, uint32_t, uint32_t) noexcept {
    return recomp_pad_init(user_ctx, 0u, 0u);
}

int32_t recomp_pad_poll_and_process(void* user_ctx, uint32_t, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr || ctx->mem == nullptr) return -1;
    (void)recomp_pad_read(user_ctx, 0x802C6EF4u, 0u);

    const uint16_t held    = ctx->host_pads[0].raw_buttons;
    const uint16_t trig    = static_cast<uint16_t>(held & static_cast<uint16_t>(~ctx->port0_prev_held));
    const uint16_t release = static_cast<uint16_t>(ctx->port0_prev_held & static_cast<uint16_t>(~held));
    uint16_t repeat        = trig;

    if (held != 0u && held == ctx->port0_prev_held) {
        ++ctx->port0_repeat_ticks;
        if (ctx->port0_repeat_ticks >= 15u && (ctx->port0_repeat_ticks % 4u) == 0u) {
            repeat = held;
        }
    } else {
        ctx->port0_repeat_ticks = 0u;
    }
    ctx->port0_prev_held = held;

    (void)ctx->mem->write_u32(abi_anchors::kPort0HeldAddr, static_cast<uint32_t>(held));
    (void)ctx->mem->write_u32(abi_anchors::kPort0TrigAddr, static_cast<uint32_t>(trig));
    (void)ctx->mem->write_u32(abi_anchors::kPort0ReleaseAddr, static_cast<uint32_t>(release));
    (void)ctx->mem->write_u32(abi_anchors::kPort0RepeatAddr, static_cast<uint32_t>(repeat));
    complete_ret(ctx, static_cast<uint32_t>(held));
    return static_cast<int32_t>(held);
}

int32_t recomp_pad_rumble_update(void* user_ctx, uint32_t chan, uint32_t cmd) noexcept {
    return recomp_pad_control_motor(user_ctx, chan, cmd);
}

const RecompCamGxPadSymbolDesc* recomp_cam_gx_pad_table(size_t& out_count) noexcept {
    out_count = kCamGxPadSymbols.size();
    return kCamGxPadSymbols.data();
}

RecompCamGxPadRegistrationSummary register_recomp_cam_gx_pad_sys(
    DecompDispatchRegistry& reg,
    const std::filesystem::path& symbols_json_path
) {
    RecompCamGxPadRegistrationSummary summary{};
    reg.configure_text_bounds(recomp_cam_gx_pad_addrs::kTextStart, recomp_cam_gx_pad_addrs::kTextEnd);

    if (!symbols_json_path.empty()) {
        size_t loaded = 0u;
        if (reg.load_symbol_manifest_file(symbols_json_path, loaded)) {
            summary.manifest_loaded = true;
            summary.symbols_loaded  = loaded;
        }
    }

    if (!summary.manifest_loaded) {
        for (const auto& entry : kCamGxPadBindings) {
            if (reg.register_known_entry_point(entry.desc.ppc_va, entry.desc.symbol_name)) {
                ++summary.symbols_loaded;
            }
        }
    }

    for (const auto& entry : kCamGxPadBindings) {
        const auto st = reg.register_handler(entry.desc.ppc_va, entry.desc.handler_label, entry.fn, true);
        if (st == DispatchRegisterStatus::Ok) {
            ++summary.handlers_registered;
        } else {
            ++summary.handlers_failed;
        }
    }

    const auto audit = reg.audit_report();
    summary.rejected_non_entry   = audit.rejected_non_entry;
    summary.rejected_out_of_text = audit.rejected_out_of_text;
    return summary;
}

} // namespace vj::decompiled
