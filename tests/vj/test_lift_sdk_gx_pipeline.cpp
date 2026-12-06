#include "decompiled/vj_lift_sdk_gx_pipeline.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {

int g_assertions = 0;

void check(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expr);
        std::exit(1);
    }
}

#define CHECK(x) check((x), #x, __LINE__)

bool approx(float a, float b, float eps = 1e-4f) {
    return std::fabs(a - b) <= eps;
}

} // namespace

int main() {
    using namespace vj::decompiled;
    using namespace vj::runtime;

    DecompDispatchRegistry reg(0x80003100u, 0x801F6760u);
    size_t sym_count = 0u;
    const GxVerifiedSymbolEntry* syms = gx_pipeline_verified_symbols(sym_count);
    CHECK(sym_count == 85u);

    for (size_t i = 0u; i < sym_count; ++i) {
        CHECK(reg.register_known_entry_point(syms[i].ppc_va, syms[i].symbol_name));
    }

    // Reject non-entry offset (+4 from GXBegin)
    const auto bad_st = reg.register_handler(
        gx_pipeline_addrs::kGXBegin + 4u,
        "bad_mid_func",
        [](void*, uint32_t, uint32_t) -> int32_t { return 0; });
    CHECK(bad_st == DispatchRegisterStatus::NonEntryHookRejected);

    const GxPipelineRegistrationResult r = register_gx_pipeline_hooks(reg);
    CHECK(r.total_attempted == 85u);
    CHECK(r.registered_count == 85u);
    CHECK(r.failed_count == 0u);

    Memory mem;
    PPCContext cpu{};
    cpu.reset(0x80003100u);
    cpu.lr = 0x80003140u;
    GxPipelineState state{};
    GxPipelineLiftContext ctx{ &cpu, &mem, &state };
    int32_t rc = -999;

    // 1. GXAttr.o
    cpu.r[3] = 9u; cpu.r[4] = 0x80400000u; cpu.r[5] = 12u;
    CHECK(reg.dispatch(gx_pipeline_addrs::kGXSetArray, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(state.vtx_arrays[9].base_va == 0x80400000u && state.vtx_arrays[9].stride == 12u);
    CHECK(cpu.pc == 0x80003140u);

    cpu.r[3] = 4u;
    CHECK(reg.dispatch(gx_pipeline_addrs::kGXSetNumTexGens, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(state.num_tex_gens == 4u);

    CHECK(reg.dispatch(gx_pipeline_addrs::kGXInvalidateVtxCache, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(state.vtx_cache_invalidations == 1u);
    CHECK(mem.fifo_bytes_written() == 1u);

    // 2. GXGeometry.o
    cpu.r[3] = 0x90u; cpu.r[4] = 2u; cpu.r[5] = 36u;
    CHECK(reg.dispatch(gx_pipeline_addrs::kGXBegin, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(state.last_prim_type == 0x90u && state.last_vtx_fmt == 2u && state.last_vtx_count == 36u);
    CHECK(state.begin_count == 1u && mem.fifo_bytes_written() == 4u);

    cpu.r[3] = 2u;
    CHECK(reg.dispatch(gx_pipeline_addrs::kGXSetCullMode, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(state.cull_mode == 2u);

    cpu.r[3] = 18u; cpu.r[4] = 3u;
    CHECK(reg.dispatch(gx_pipeline_addrs::kGXSetLineWidth, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(state.line_width == 18u && state.line_tex_off == 3u);

    // 3. GXLight.o
    const uint32_t light_va = 0x80500000u;
    mem.write_u32(light_va + 0x0Cu, 0xFF8040FFu);
    cpu.r[3] = light_va;
    cpu.f[1] = 1.0; cpu.f[2] = 0.5; cpu.f[3] = 0.25;
    cpu.f[4] = 0.9; cpu.f[5] = 0.1; cpu.f[6] = 0.01;
    CHECK(reg.dispatch(gx_pipeline_addrs::kGXInitLightAttn, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(approx(mem.read_f32(light_va + 0x14u), 0.5f));

    cpu.r[3] = light_va;
    cpu.f[1] = 0.0; cpu.f[2] = 1.0; cpu.f[3] = 0.0;
    CHECK(reg.dispatch(gx_pipeline_addrs::kGXInitLightDir, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(approx(mem.read_f32(light_va + 0x38u), -1.0f));

    cpu.r[3] = light_va; cpu.r[4] = 0x04u; // GX_LIGHT2
    CHECK(reg.dispatch(gx_pipeline_addrs::kGXLoadLightObjImm, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(state.lights[2].color_rgba == 0xFF8040FFu);
    CHECK(approx(state.lights[2].dir_y, -1.0f));
    CHECK(state.lights[2].load_count == 1u);

    // 4. GXTexture.o
    const uint32_t tex_obj_va = 0x80501000u;
    const uint32_t img_va = 0x80600000u;
    cpu.r[3] = tex_obj_va; cpu.r[4] = img_va; cpu.r[5] = 256u; cpu.r[6] = 128u;
    cpu.r[7] = 9u; cpu.r[8] = 1u; cpu.r[9] = 1u; cpu.r[10] = 3u;
    CHECK(reg.dispatch(gx_pipeline_addrs::kGXInitTexObjCI, &ctx, 0u, 0u, rc) && rc == 0);

    cpu.r[3] = tex_obj_va; cpu.r[4] = 2u;
    CHECK(reg.dispatch(gx_pipeline_addrs::kGXLoadTexObj, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(state.bound_textures[2].width == 256u && state.bound_textures[2].height == 128u);
    CHECK(state.bound_textures[2].format == 9u && state.bound_textures[2].image_va == img_va);
    CHECK(state.bound_textures[2].tlut_name == 3u);

    cpu.r[3] = 0x80100000u;
    CHECK(reg.dispatch(gx_pipeline_addrs::kGXSetTexRegionCallback, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(cpu.r[3] == 0u && state.tex_region_cb_va == 0x80100000u);

    // 5. GXBump.o
    const uint32_t ind_mtx_va = 0x80502000u;
    mem.write_f32(ind_mtx_va + 0u, 0.5f);
    mem.write_f32(ind_mtx_va + 16u, 0.5f);
    cpu.r[3] = 1u; cpu.r[4] = ind_mtx_va; cpu.r[5] = 2u;
    CHECK(reg.dispatch(gx_pipeline_addrs::kGXSetIndTexMtx, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(approx(state.ind_mtx[0][0], 0.5f) && state.ind_mtx_scale_exp[0] == 2);

    cpu.r[3] = 2u;
    CHECK(reg.dispatch(gx_pipeline_addrs::kGXSetNumIndStages, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(state.num_ind_stages == 2u);

    // 6. GXTev.o
    cpu.r[3] = 0u; cpu.r[4] = 0u; // GX_MODULATE
    CHECK(reg.dispatch(gx_pipeline_addrs::kGXSetTevOp, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(state.tev_stages[0].color_c == 8u && state.tev_stages[0].alpha_c == 4u);

    cpu.r[3] = 3u;
    CHECK(reg.dispatch(gx_pipeline_addrs::kGXSetNumTevStages, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(state.num_tev_stages == 3u);

    cpu.r[3] = 4u; cpu.r[4] = 128u; cpu.r[5] = 0u; cpu.r[6] = 7u; cpu.r[7] = 0u;
    CHECK(reg.dispatch(gx_pipeline_addrs::kGXSetAlphaCompare, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(state.alpha_comp0 == 4u && state.alpha_ref0 == 128u);

    // 7. GXPixel.o
    cpu.r[3] = 1u; cpu.r[4] = 4u; cpu.r[5] = 5u; cpu.r[6] = 0u;
    CHECK(reg.dispatch(gx_pipeline_addrs::kGXSetBlendMode, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(state.blend_type == 1u && state.blend_src == 4u && state.blend_dst == 5u);

    cpu.r[3] = 1u; cpu.r[4] = 3u; cpu.r[5] = 1u;
    CHECK(reg.dispatch(gx_pipeline_addrs::kGXSetZMode, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(state.z_compare_enable && state.z_func == 3u && state.z_update_enable);

    // 8. GXDisplayList.o
    const uint32_t dl_va = 0x80503000u;
    cpu.r[3] = dl_va; cpu.r[4] = 64u;
    CHECK(reg.dispatch(gx_pipeline_addrs::kGXCallDisplayList, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(state.display_list_calls == 1u && state.display_list_bytes == 64u);
    CHECK(state.last_display_list_va == dl_va);

    // 9. GXTransform.o
    cpu.f[1] = 0.0; cpu.f[2] = 0.0; cpu.f[3] = 640.0; cpu.f[4] = 480.0; cpu.f[5] = 0.0; cpu.f[6] = 1.0;
    CHECK(reg.dispatch(gx_pipeline_addrs::kGXSetViewport, &ctx, 0u, 0u, rc) && rc == 0);

    const uint32_t vp_va = 0x80504000u;
    cpu.r[3] = vp_va;
    CHECK(reg.dispatch(gx_pipeline_addrs::kGXGetViewportv, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(approx(mem.read_f32(vp_va + 8u), 640.0f) && approx(mem.read_f32(vp_va + 12u), 480.0f));

    // Ortho GXProject roundtrip: identity MV + identity ortho => (0,0,0) maps to (320, 240, 1)
    const uint32_t mv_va = 0x80504100u;
    mem.write_f32(mv_va + 0u, 1.0f);
    mem.write_f32(mv_va + 20u, 1.0f);
    mem.write_f32(mv_va + 40u, 1.0f);
    const uint32_t pm_va = 0x80504200u;
    mem.write_f32(pm_va + 0u, 1.0f); // ortho
    mem.write_f32(pm_va + 4u, 1.0f);
    mem.write_f32(pm_va + 12u, 1.0f);
    mem.write_f32(pm_va + 20u, 1.0f);
    const uint32_t sx_va = 0x80504300u;
    const uint32_t sy_va = 0x80504304u;
    const uint32_t sz_va = 0x80504308u;
    cpu.f[1] = 0.0; cpu.f[2] = 0.0; cpu.f[3] = 0.0;
    cpu.r[3] = mv_va; cpu.r[4] = pm_va; cpu.r[5] = vp_va;
    cpu.r[6] = sx_va; cpu.r[7] = sy_va; cpu.r[8] = sz_va;
    CHECK(reg.dispatch(gx_pipeline_addrs::kGXProject, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(approx(mem.read_f32(sx_va), 320.0f));
    CHECK(approx(mem.read_f32(sy_va), 240.0f));
    CHECK(approx(mem.read_f32(sz_va), 1.0f));

    cpu.r[3] = 16u; cpu.r[4] = 24u; cpu.r[5] = 608u; cpu.r[6] = 432u;
    CHECK(reg.dispatch(gx_pipeline_addrs::kGXSetScissor, &ctx, 0u, 0u, rc) && rc == 0);
    CHECK(state.scissor_x == 16u && state.scissor_y == 24u && state.scissor_w == 608u && state.scissor_h == 432u);

    // Smoke-dispatch every single registered handler to ensure all 85 run cleanly
    for (size_t i = 0u; i < sym_count; ++i) {
        cpu.r[3] = 0x80505000u;
        cpu.r[4] = 0x80505100u;
        cpu.r[5] = 0x80505200u;
        cpu.r[6] = 0x80505300u;
        cpu.r[7] = 0x80505400u;
        cpu.r[8] = 0x80505500u;
        if (syms[i].ppc_va == gx_pipeline_addrs::kGXCallDisplayList) {
            cpu.r[4] = 32u;
        }
        CHECK(reg.dispatch(syms[i].ppc_va, &ctx, 0u, 0u, rc));
        CHECK(rc == 0);
    }

    std::printf("test_lift_sdk_gx_pipeline PASSED (%d assertions, %llu calls)\n",
                g_assertions,
                static_cast<unsigned long long>(state.total_dispatched_calls));
    return 0;
}
