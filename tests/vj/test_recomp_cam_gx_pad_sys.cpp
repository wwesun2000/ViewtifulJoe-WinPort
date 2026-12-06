#include "decompiled/vj_recomp_cam_gx_pad_sys.hpp"

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iostream>

namespace {

int g_pass = 0;
int g_fail = 0;

void check_impl(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_pass;
    } else {
        ++g_fail;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check_impl((expr), #expr, __LINE__)

bool near_f(float a, float b, float eps = 1e-3f) {
    return std::fabs(a - b) <= eps;
}

std::filesystem::path find_symbols_manifest() {
    const std::filesystem::path candidates[] = {
        std::filesystem::path("re_data/vj_text_symbols.json"),
        std::filesystem::path("../re_data/vj_text_symbols.json"),
        std::filesystem::path("../../re_data/vj_text_symbols.json"),
        std::filesystem::path("vj_text_symbols.json")
    };
    for (const auto& p : candidates) {
        if (std::filesystem::exists(p)) {
            return p;
        }
    }
    return {};
}

} // namespace

int main() {
    using namespace vj::decompiled;
    using namespace vj::runtime;

    // 1. Verify all 24 symbols are aligned and within [0x80003100, 0x801F6760)
    size_t count = 0u;
    const auto* table = recomp_cam_gx_pad_table(count);
    VJ_CHECK(table != nullptr && count == 24u);
    for (size_t i = 0u; i < count; ++i) {
        VJ_CHECK((table[i].ppc_va & 3u) == 0u);
        VJ_CHECK(table[i].ppc_va >= recomp_cam_gx_pad_addrs::kTextStart);
        VJ_CHECK(table[i].ppc_va < recomp_cam_gx_pad_addrs::kTextEnd);
    }

    // 2. Register against real vj_text_symbols.json and verify zero rejections
    DecompDispatchRegistry reg(recomp_cam_gx_pad_addrs::kTextStart, recomp_cam_gx_pad_addrs::kTextEnd);
    const auto manifest = find_symbols_manifest();
    const auto summary  = register_recomp_cam_gx_pad_sys(reg, manifest);
    VJ_CHECK(summary.handlers_registered == 24u);
    VJ_CHECK(summary.handlers_failed == 0u);
    VJ_CHECK(summary.rejected_non_entry == 0u);
    VJ_CHECK(summary.rejected_out_of_text == 0u);
    if (!manifest.empty()) {
        VJ_CHECK(summary.manifest_loaded);
        VJ_CHECK(summary.symbols_loaded >= 5000u);
    }

    // 3. Setup Memory + PPCContext + RecompCamGxPadContext
    Memory mem;
    PPCContext cpu;
    cpu.reset(recomp_cam_gx_pad_addrs::kFnPrimary3dPersp, 0x817FFF00u, abi_anchors::kR13Sda1Base, abi_anchors::kR2Sda2Base);
    cpu.lr = 0x800E1D74u;

    RecompCamGxPadContext ctx{};
    ctx.mem = &mem;
    ctx.cpu = &cpu;
    ctx.reset_state();

    // 4. Test 3D Perspective (4:3 vs 16:9 vs 21:9) directly in BE MEM1
    int32_t rc = 0;
    constexpr uint32_t kMtx44Va = 0x80360000u;
    cpu.f[1] = 45.0; // fovy
    cpu.f[2] = 4.0 / 3.0; // source aspect
    cpu.f[3] = 1.0; // near
    cpu.f[4] = 100000.0; // far

    ctx.aspect_mode = RecompAspectMode::Classic43;
    VJ_CHECK(reg.dispatch(recomp_cam_gx_pad_addrs::kSdkCMtxPerspective, &ctx, kMtx44Va, 0u, rc));
    BeMtx44 m43{};
    VJ_CHECK(read_be_mtx44(mem, kMtx44Va, m43));

    ctx.aspect_mode = RecompAspectMode::Widescreen169;
    VJ_CHECK(reg.dispatch(recomp_cam_gx_pad_addrs::kSdkCMtxPerspective, &ctx, kMtx44Va, 0u, rc));
    BeMtx44 m169{};
    VJ_CHECK(read_be_mtx44(mem, kMtx44Va, m169));
    VJ_CHECK(near_f(m169.m[0][0], m43.m[0][0] / (16.0f / 12.0f)));
    VJ_CHECK(near_f(m169.m[1][1], m43.m[1][1]));

    ctx.aspect_mode = RecompAspectMode::Ultrawide219;
    VJ_CHECK(reg.dispatch(recomp_cam_gx_pad_addrs::kSdkCMtxPerspective, &ctx, kMtx44Va, 0u, rc));
    BeMtx44 m219{};
    VJ_CHECK(read_be_mtx44(mem, kMtx44Va, m219));
    VJ_CHECK(near_f(m219.m[0][0], m43.m[0][0] / (21.0f / 12.0f)));

    // Primary 3D camera hook updates g_sys+0x1A3C
    ctx.aspect_mode = RecompAspectMode::Widescreen169;
    VJ_CHECK(reg.dispatch(recomp_cam_gx_pad_addrs::kFnPrimary3dPersp, &ctx, 0u, 0u, rc));
    const uint32_t g_sys = mem.read_u32(abi_anchors::kGSysPtrAddr);
    BeMtx44 gsys_proj{};
    VJ_CHECK(read_be_mtx44(mem, g_sys + GSysView::kOffCached3dProjMtx, gsys_proj));
    VJ_CHECK(near_f(gsys_proj.m[0][0], m169.m[0][0]));

    // 5. Test 2D Ortho centered widescreen preservation in BE MEM1
    cpu.f[1] = 0.0;   // top
    cpu.f[2] = 480.0; // bottom
    cpu.f[3] = 0.0;   // left
    cpu.f[4] = 640.0; // right
    cpu.f[5] = 0.0;   // near
    cpu.f[6] = -100.0;// far
    ctx.aspect_mode = RecompAspectMode::Widescreen169;
    VJ_CHECK(reg.dispatch(recomp_cam_gx_pad_addrs::kSdkCMtxOrtho, &ctx, kMtx44Va, 0u, rc));
    BeMtx44 o169{};
    VJ_CHECK(read_be_mtx44(mem, kMtx44Va, o169));
    // Verify center x=320 maps to NDC 0.0
    const float ndc_center = o169.m[0][0] * 320.0f + o169.m[0][3];
    VJ_CHECK(near_f(ndc_center, 0.0f));
    // Verify 16:9 expanded span = 640 * (4/3) = 853.3333 -> m[0][0] == 2 / 853.3333
    VJ_CHECK(near_f(o169.m[0][0], 2.0f / (640.0f * (4.0f / 3.0f))));

    // 6. Test BeMtx34 identity / trans / scale roundtrip
    constexpr uint32_t kMtx34Va = 0x80360100u;
    VJ_CHECK(reg.dispatch(recomp_cam_gx_pad_addrs::kSdkPSMTXIdentity, &ctx, kMtx34Va, 0u, rc));
    BeMtx34 id34{};
    VJ_CHECK(read_be_mtx34(mem, kMtx34Va, id34));
    VJ_CHECK(near_f(id34.m[0][0], 1.0f) && near_f(id34.m[1][1], 1.0f) && near_f(id34.m[2][2], 1.0f));

    cpu.f[1] = 10.0; cpu.f[2] = 20.0; cpu.f[3] = 30.0;
    VJ_CHECK(reg.dispatch(recomp_cam_gx_pad_addrs::kSdkPSMTXTrans, &ctx, kMtx34Va, 0u, rc));
    BeMtx34 tr34{};
    VJ_CHECK(read_be_mtx34(mem, kMtx34Va, tr34));
    VJ_CHECK(near_f(tr34.m[0][3], 10.0f) && near_f(tr34.m[1][3], 20.0f) && near_f(tr34.m[2][3], 30.0f));

    // 7. Test GX Scissor clamping, GXCopyTex, GXCopyDisp, GXFlush, GXDrawDone
    cpu.r[5] = 999u; // exceeds 640 -> clamped
    cpu.r[6] = 800u; // exceeds 480 -> clamped
    VJ_CHECK(reg.dispatch(recomp_cam_gx_pad_addrs::kSdkGXSetScissor, &ctx, 40u, 20u, rc));
    VJ_CHECK(ctx.active_scissor.x == 40u && ctx.active_scissor.y == 20u);
    VJ_CHECK(ctx.active_scissor.w == 600u && ctx.active_scissor.h == 460u);

    VJ_CHECK(reg.dispatch(recomp_cam_gx_pad_addrs::kFnGxFrameBeginVp, &ctx, 0u, 0u, rc));
    VJ_CHECK(mem.read_u32(g_sys + GSysView::kOffViewportW) == 600u);

    VJ_CHECK(reg.dispatch(recomp_cam_gx_pad_addrs::kSdkGXCopyTex, &ctx, 0x80200000u, 1u, rc));
    VJ_CHECK(ctx.gx_copy_tex_count == 1u && ctx.last_tex_copy_dest == 0x80200000u);
    VJ_CHECK(reg.dispatch(recomp_cam_gx_pad_addrs::kSdkGXCopyDisp, &ctx, 0x80500000u, 1u, rc));
    VJ_CHECK(mem.read_u32(g_sys + GSysView::kOffXfbActiveDrawPtr) == 0x80500000u);
    VJ_CHECK(reg.dispatch(recomp_cam_gx_pad_addrs::kSdkGXFlush, &ctx, 0u, 0u, rc));
    VJ_CHECK(reg.dispatch(recomp_cam_gx_pad_addrs::kSdkGXDrawDone, &ctx, 0u, 0u, rc));
    VJ_CHECK(ctx.gx_flush_count == 1u && ctx.gx_draw_done_count == 1u);

    // 8. Test SI PAD init, clamp, edge-trigger extraction at verified abi_anchors::kPort0*Addr & rumble
    VJ_CHECK(reg.dispatch(recomp_cam_gx_pad_addrs::kFnPadInitWrapper, &ctx, 0u, 0u, rc));
    VJ_CHECK(ctx.pad_initialized);

    ctx.host_pads[0].raw_buttons = 0x0140u; // A | L(Slow)
    ctx.host_pads[0].stick_x     = 125;
    VJ_CHECK(reg.dispatch(recomp_cam_gx_pad_addrs::kSdkPADClamp, &ctx, 0u, 0u, rc));
    VJ_CHECK(ctx.host_pads[0].stick_x == 100);

    VJ_CHECK(reg.dispatch(recomp_cam_gx_pad_addrs::kFnPadPollAndProcess, &ctx, 0u, 0u, rc));
    VJ_CHECK(mem.read_u32(abi_anchors::kPort0HeldAddr) == 0x0140u);
    VJ_CHECK(mem.read_u32(abi_anchors::kPort0TrigAddr) == 0x0140u);
    VJ_CHECK(mem.read_u32(abi_anchors::kPort0ReleaseAddr) == 0u);

    // Next frame: release A, keep L(Slow), press R(Mach = 0x0020)
    ctx.host_pads[0].raw_buttons = 0x0060u;
    VJ_CHECK(reg.dispatch(recomp_cam_gx_pad_addrs::kFnPadPollAndProcess, &ctx, 0u, 0u, rc));
    VJ_CHECK(mem.read_u32(abi_anchors::kPort0HeldAddr) == 0x0060u);
    VJ_CHECK(mem.read_u32(abi_anchors::kPort0TrigAddr) == 0x0020u);
    VJ_CHECK(mem.read_u32(abi_anchors::kPort0ReleaseAddr) == 0x0100u);

    VJ_CHECK(reg.dispatch(recomp_cam_gx_pad_addrs::kFnPadRumbleUpdate, &ctx, 0u, 1u, rc));
    VJ_CHECK(ctx.host_pads[0].rumble_cmd == 1u && ctx.rumble_updates == 1u);

    std::cout << "[test_recomp_cam_gx_pad_sys] passed=" << g_pass
              << " failed=" << g_fail << "\n";
    return (g_fail == 0 && g_pass >= 45) ? 0 : 1;
}
