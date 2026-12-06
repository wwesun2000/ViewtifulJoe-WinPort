#ifndef VJ_HAS_GFX
#define VJ_HAS_GFX 1
#endif

#include "vj_gx_types.hpp"
#include "vj_host_common.hpp"
#include "vj_gx_fifo.hpp"
#include "vj_game_adapter.hpp"
#include "vj_gx_parity_fixes.hpp"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <vector>

namespace {

int g_failures = 0;

void check_true(bool cond, const char* expr, int line) {
    if (!cond) {
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
        ++g_failures;
    }
}

void check_near(float actual, float expected, float eps, const char* label, int line) {
    if (std::fabs(actual - expected) > eps) {
        std::cerr << "[FAIL] line " << line << ": " << label
                  << " actual=" << actual << " expected=" << expected << "\n";
        ++g_failures;
    }
}

#define CHECK(expr) check_true((expr), #expr, __LINE__)
#define CHECK_NEAR(a, e, eps) check_near((a), (e), (eps), #a, __LINE__)

void push_be16(std::vector<uint8_t>& buf, uint16_t v) {
    buf.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
    buf.push_back(static_cast<uint8_t>(v & 0xFFu));
}

void push_be32(std::vector<uint8_t>& buf, uint32_t v) {
    buf.push_back(static_cast<uint8_t>((v >> 24u) & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 16u) & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 8u)  & 0xFFu));
    buf.push_back(static_cast<uint8_t>(v & 0xFFu));
}

void push_be_f32(std::vector<uint8_t>& buf, float f) {
    uint32_t bits = 0u;
    std::memcpy(&bits, &f, sizeof(bits));
    push_be32(buf, bits);
}

void emit_bp(std::vector<uint8_t>& fifo, uint8_t reg, uint32_t val24) {
    fifo.push_back(0x61u);
    push_be32(fifo, (static_cast<uint32_t>(reg) << 24u) | (val24 & 0x00FFFFFFu));
}

void emit_cp(std::vector<uint8_t>& fifo, uint8_t reg, uint32_t val32) {
    fifo.push_back(0x08u);
    fifo.push_back(reg);
    push_be32(fifo, val32);
}

void emit_direct_quad_f32(
    std::vector<uint8_t>& fifo,
    float x0, float y0,
    float x1, float y1
) {
    // VCD_LO: POS = direct (1) at bits 9..10 => (1 << 9) = 0x200
    emit_cp(fifo, 0x50u, 0x00000200u);
    emit_cp(fifo, 0x60u, 0x00000000u);
    // VAT_A[0]: pos_xyz=1 (bit 0), pos_fmt=4 (F32 at bits 1..3) => 1 | (4 << 1) = 9
    emit_cp(fifo, 0x70u, 0x00000009u);

    fifo.push_back(vj::GX_QUADS);
    push_be16(fifo, 4u);
    const float verts[4][3] = {
        {x0, y0, 0.0f},
        {x1, y0, 0.0f},
        {x1, y1, 0.0f},
        {x0, y1, 0.0f}
    };
    for (const auto& v : verts) {
        push_be_f32(fifo, v[0]);
        push_be_f32(fifo, v[1]);
        push_be_f32(fifo, v[2]);
    }
}

void test_bp_alpha_compare_zcomploc_cmode0_and_konst() {
    vj::runtime::VjGxFifoDecoder dec;
    vj::runtime::Memory mem{};

    // Verify default GVFJ08 EFB 512x448 initialization before any BP 0x49/0x4A writes
    const auto def_src = dec.disp_copy_src();
    CHECK(def_src[0] == 0u);
    CHECK(def_src[1] == 0u);
    CHECK(def_src[2] == 512u);
    CHECK(def_src[3] == 448u);
    CHECK(dec.z_comp_loc() == true);
    CHECK(dec.alpha_compare().is_always_pass());
    CHECK(dec.blend_subtract() == false);
    CHECK(dec.blend_logic_en() == false);

    std::vector<uint8_t> fifo;

    // BP 0xF3: AlphaCompare: comp0=GEQUAL(6), ref0=0x80, op=AND(0), comp1=LESS(1), ref1=0xF0
    const uint32_t bp_f3 =
        (0x80u) | (0xF0u << 8u) | (6u << 16u) | (1u << 19u) | (0u << 22u);
    emit_bp(fifo, 0xF3u, bp_f3);

    // BP 0x43: PE_CONTROL with ZCompLoc = 0 (after texture, required for alpha-tested discards)
    emit_bp(fifo, 0x43u, 0x00000000u);

    // BP 0x41: CMODE0 with blend_en=1 (bit 0), logic_en=1 (bit 1), dst=6 (bits 5..7),
    // src=2 (bits 8..10), subtract=1 (bit 11), logic_op=10 (bits 12..15)
    const uint32_t bp_41 =
        (1u << 0u) | (1u << 1u) | (6u << 5u) | (2u << 8u) | (1u << 11u) | (10u << 12u);
    emit_bp(fifo, 0x41u, bp_41);

    // BP 0xE0..0xE7 with bit 23 set: Konst kcolor[0..3]
    // kcolor[2] (reg 0xE4 / 0xE5): R=230, G=33, B=23, A=204
    const uint32_t k2_ra = 0x800000u | (230u) | (204u << 12u);
    const uint32_t k2_bg = 0x800000u | (23u)  | (33u << 12u);
    emit_bp(fifo, 0xE4u, k2_ra);
    emit_bp(fifo, 0xE5u, k2_bg);

    // Also verify non-Konst TEV color register C1 (0xE4/0xE5 without bit 23) does not overwrite kcolor[2]
    emit_bp(fifo, 0xE4u, (64u) | (128u << 12u));
    emit_bp(fifo, 0xE5u, (32u) | (96u << 12u));

    // BP 0xF6: TEV_KSEL_0 selecting K2 RGB (kcsel=14) at bits 4..8 and K2 Alpha (kasel=30) at bits 9..13
    const uint32_t bp_f6 = (14u << 4u) | (30u << 9u);
    emit_bp(fifo, 0xF6u, bp_f6);

    // Emit a quad in default 512x448 ortho space
    emit_direct_quad_f32(fifo, 0.0f, 0.0f, 512.0f, 448.0f);

    dec.push_fifo_bytes(fifo.data(), fifo.size(), mem);
    vj::GXFrameData frame = dec.take_frame(0x080C16FFu, 0u);

    CHECK(frame.disp_copy_src[2] == 512u);
    CHECK(frame.disp_copy_src[3] == 448u);
    CHECK(frame.draw_batches.size() == 1u);
    if (!frame.draw_batches.empty()) {
        const auto& b = frame.draw_batches[0];
        CHECK(b.z_comp_loc == false);
        CHECK(b.blend_type == 1u);
        CHECK(b.blend_src == 2u);
        CHECK(b.blend_dst == 6u);
        CHECK(b.blend_subtract == true);
        CHECK(b.blend_logic_en == true);
        CHECK(b.blend_logic_op == 10u);

        CHECK(b.alpha_compare.comp0 == vj::GX_CMP_GEQUAL);
        CHECK(b.alpha_compare.ref0  == 0x80u);
        CHECK(b.alpha_compare.op    == vj::GX_AOP_AND);
        CHECK(b.alpha_compare.comp1 == vj::GX_CMP_LESS);
        CHECK(b.alpha_compare.ref1  == 0xF0u);
        CHECK(!b.alpha_compare.is_always_pass());

        // Cross-check AlphaCompare evaluator parity with vj_gx_parity_fixes.hpp
        for (uint32_t a = 0u; a <= 255u; ++a) {
            const uint8_t au8 = static_cast<uint8_t>(a);
            const bool r_common = vj::eval_gx_alpha_compare(au8, b.alpha_compare);
            const bool r_ref = vj::gfx_parity::eval_gx_alpha_compare(
                au8,
                static_cast<vj::gfx_parity::GxCompare>(b.alpha_compare.comp0),
                b.alpha_compare.ref0,
                static_cast<vj::gfx_parity::GxAlphaOp>(b.alpha_compare.op),
                static_cast<vj::gfx_parity::GxCompare>(b.alpha_compare.comp1),
                b.alpha_compare.ref1);
            CHECK(r_common == r_ref);
        }
        CHECK(vj::eval_gx_alpha_compare(0x7Fu, b.alpha_compare) == false);
        CHECK(vj::eval_gx_alpha_compare(0x80u, b.alpha_compare) == true);
        CHECK(vj::eval_gx_alpha_compare(0xEFu, b.alpha_compare) == true);
        CHECK(vj::eval_gx_alpha_compare(0xF0u, b.alpha_compare) == false);

        // Verify Konst kcolor[2] and resolved batch.konst_color
        CHECK_NEAR(b.konst_colors[2][0], 230.0f / 255.0f, 1e-4f);
        CHECK_NEAR(b.konst_colors[2][1],  33.0f / 255.0f, 1e-4f);
        CHECK_NEAR(b.konst_colors[2][2],  23.0f / 255.0f, 1e-4f);
        CHECK_NEAR(b.konst_colors[2][3], 204.0f / 255.0f, 1e-4f);
        CHECK_NEAR(b.konst_color[0], 230.0f / 255.0f, 1e-4f);
        CHECK_NEAR(b.konst_color[1],  33.0f / 255.0f, 1e-4f);
        CHECK_NEAR(b.konst_color[2],  23.0f / 255.0f, 1e-4f);
        CHECK_NEAR(b.konst_color[3], 204.0f / 255.0f, 1e-4f);
    }

    // Verify BP 0x49 / 0x4A override capability is preserved
    std::vector<uint8_t> fifo_override;
    emit_bp(fifo_override, 0x49u, (16u) | (8u << 10u));          // x=16, y=8
    emit_bp(fifo_override, 0x4Au, (639u) | (479u << 10u));       // w=640, h=480
    emit_bp(fifo_override, 0x43u, (1u << 6u));                   // ZCompLoc = 1
    dec.push_fifo_bytes(fifo_override.data(), fifo_override.size(), mem);
    const auto ov = dec.disp_copy_src();
    CHECK(ov[0] == 16u && ov[1] == 8u && ov[2] == 640u && ov[3] == 480u);
    CHECK(dec.z_comp_loc() == true);
}

void test_symmetric_512x448_widescreen_and_vfx_mask() {
    // 1. Symmetric 512x448 ortho parity with vj_gx_parity_fixes.hpp
    constexpr float k16x9 = 16.0f / 9.0f;
    constexpr float k21x9 = 21.0f / 9.0f;

    const auto r16 = vj::compute_symmetric_512x448_ortho(k16x9);
    const auto p16 = vj::gfx_parity::compute_symmetric_512x448_ortho(k16x9);
    CHECK_NEAR(r16.left,   p16.left,   1e-4f);
    CHECK_NEAR(r16.right,  p16.right,  1e-4f);
    CHECK_NEAR(r16.top,    p16.top,    1e-4f);
    CHECK_NEAR(r16.bottom, p16.bottom, 1e-4f);
    // 512 * (16/9)/(4/3) = 512 * 4/3 = 682.6667 => pad_x = 85.3333
    CHECK_NEAR(r16.left,  -85.3333f, 1e-3f);
    CHECK_NEAR(r16.right, 597.3333f, 1e-3f);

    const auto r21 = vj::compute_symmetric_512x448_ortho(k21x9);
    const auto p21 = vj::gfx_parity::compute_symmetric_512x448_ortho(k21x9);
    CHECK_NEAR(r21.left,  p21.left,  1e-4f);
    CHECK_NEAR(r21.right, p21.right, 1e-4f);

    // 2. Centered 4:3 HUD safe zone vs full-width VFX cinema bar mask detection
    vj::GXDrawBatch hud_batch{};
    hud_batch.proj_type   = 1u;
    hud_batch.index_offset = 0u;
    hud_batch.index_count  = 6u;
    hud_batch.z_enable     = false;
    hud_batch.z_write      = false;
    vj::fill_ortho_rect(hud_batch.proj_mtx, 0.0f, 0.0f, 512.0f, 448.0f);

    // Small HUD badge in top-left (32..160, 24..72) must stay in centered 4:3 HUD safe zone
    const vj::GXVertex hud_verts[4] = {
        {{32.0f,  24.0f, 0.0f}, {}, {}, {}},
        {{160.0f, 24.0f, 0.0f}, {}, {}, {}},
        {{160.0f, 72.0f, 0.0f}, {}, {}, {}},
        {{32.0f,  72.0f, 0.0f}, {}, {}, {}}
    };
    const uint32_t quad_idx[6] = {0u, 1u, 2u, 0u, 2u, 3u};
    CHECK(!vj::should_ortho_batch_fill_efb(hud_batch, hud_verts, 4u, quad_idx, 6u, 0.0f, 0.0f, 512.0f, 448.0f));

    // Top VFX cinema letterbox bar (0..512, 0..56) must fill full EFB width in 16:9/21:9
    const vj::GXVertex vfx_bar_verts[4] = {
        {{0.0f,   0.0f,  0.0f}, {}, {}, {}},
        {{512.0f, 0.0f,  0.0f}, {}, {}, {}},
        {{512.0f, 56.0f, 0.0f}, {}, {}, {}},
        {{0.0f,   56.0f, 0.0f}, {}, {}, {}}
    };
    CHECK(vj::is_fullwidth_vfx_film_mask_quad(hud_batch, vfx_bar_verts, 4u, quad_idx, 6u, 0.0f, 0.0f, 512.0f, 448.0f));
    CHECK(vj::should_ortho_batch_fill_efb(hud_batch, vfx_bar_verts, 4u, quad_idx, 6u, 0.0f, 0.0f, 512.0f, 448.0f));

    // Fullscreen 512x448 VFX fade quad must also fill full EFB width
    const vj::GXVertex full_verts[4] = {
        {{0.0f,   0.0f,   0.0f}, {}, {}, {}},
        {{512.0f, 0.0f,   0.0f}, {}, {}, {}},
        {{512.0f, 448.0f, 0.0f}, {}, {}, {}},
        {{0.0f,   448.0f, 0.0f}, {}, {}, {}}
    };
    CHECK(vj::should_ortho_batch_fill_efb(hud_batch, full_verts, 4u, quad_idx, 6u, 0.0f, 0.0f, 512.0f, 448.0f));
}

void test_yuy2_odd_width_bounds_guard() {
    // Odd width = 5, height = 3 => min_stride = ((5+1)&~1)*2 = 12 bytes/row => 36 bytes
    constexpr uint32_t kW = 5u;
    constexpr uint32_t kH = 3u;
    std::vector<uint8_t> yuy2(36u, 0u);
    for (uint32_t y = 0u; y < kH; ++y) {
        for (uint32_t x = 0u; x < 6u; x += 2u) {
            const size_t off = static_cast<size_t>(y) * 12u + static_cast<size_t>(x) * 2u;
            yuy2[off + 0u] = 235u; // Y0 white
            yuy2[off + 1u] = 128u; // U neutral
            yuy2[off + 2u] = 16u;  // Y1 black
            yuy2[off + 3u] = 128u; // V neutral
        }
    }

    std::vector<uint8_t> rgba_common;
    std::vector<uint8_t> rgba_ref;
    CHECK(vj::convert_gc_xfb_yuy2_to_rgba8(yuy2.data(), yuy2.size(), kW, kH, rgba_common));
    CHECK(vj::gfx_parity::convert_yuy2_be_to_rgba8_safe(yuy2.data(), yuy2.size(), kW, kH, rgba_ref));
    CHECK(rgba_common.size() == static_cast<size_t>(kW) * static_cast<size_t>(kH) * 4u);
    CHECK(rgba_common == rgba_ref);

    // Truncated input buffer must be rejected safely
    CHECK(!vj::convert_gc_xfb_yuy2_to_rgba8(yuy2.data(), yuy2.size() - 1u, kW, kH, rgba_common));
    // Zero dimensions or huge overflow dimensions must be rejected safely
    CHECK(!vj::convert_gc_xfb_yuy2_to_rgba8(yuy2.data(), yuy2.size(), 0u, kH, rgba_common));
    CHECK(!vj::convert_gc_xfb_yuy2_to_rgba8(yuy2.data(), yuy2.size(), 20000u, 20000u, rgba_common));
}

void test_card1_widescreen_dual_aspect_hotpatch() {
    // Allocate a minimal 2.5 MB MEM1 slice covering both 0x801F6880 and 0x8020DD18
    constexpr size_t kMemSize = 0x00220000u;
    std::vector<uint8_t> mem1(kMemSize, 0u);

    auto write_be32 = [&](uint32_t va, uint32_t bits) {
        const size_t off = static_cast<size_t>(va - 0x80000000u);
        mem1[off + 0u] = static_cast<uint8_t>((bits >> 24u) & 0xFFu);
        mem1[off + 1u] = static_cast<uint8_t>((bits >> 16u) & 0xFFu);
        mem1[off + 2u] = static_cast<uint8_t>((bits >> 8u)  & 0xFFu);
        mem1[off + 3u] = static_cast<uint8_t>(bits & 0xFFu);
    };
    auto read_be_f32 = [&](uint32_t va) -> float {
        const size_t off = static_cast<size_t>(va - 0x80000000u);
        const uint32_t bits =
            (static_cast<uint32_t>(mem1[off + 0u]) << 24u) |
            (static_cast<uint32_t>(mem1[off + 1u]) << 16u) |
            (static_cast<uint32_t>(mem1[off + 2u]) << 8u)  |
            static_cast<uint32_t>(mem1[off + 3u]);
        return vj::ieee754_u32_to_float(bits);
    };

    const auto adapter = vj::make_gvfj08_adapter();
    CHECK(adapter.widescreen.perspective_aspect_const_addrs.size() == 2u);
    CHECK(adapter.widescreen.perspective_aspect_const_addrs[0] == vj::kGvfj08PerspAspectMainVa);
    CHECK(adapter.widescreen.perspective_aspect_const_addrs[1] == vj::kGvfj08PerspAspectLightVa);

    // Guard check: uninitialized 0x00000000 slots must NOT be overwritten when force_overwrite == false
    const auto skip_res = vj::apply_card1_widescreen_aspect_patch_mem1(
        mem1.data(), mem1.size(), 16.0f / 9.0f, adapter.widescreen.perspective_aspect_const_addrs, false);
    CHECK(skip_res.patched_count == 0u);

    // Seed authentic GVFJ08 Rev 0 4:3 float constants (0x3FAAAAAB)
    write_be32(vj::kGvfj08PerspAspectMainVa,  vj::kGvfj08Native43AspectBits);
    write_be32(vj::kGvfj08PerspAspectLightVa, vj::kGvfj08Native43AspectBits);

    // Hot-patch to 16:9
    const auto res_16x9 = vj::apply_card1_widescreen_aspect_patch_mem1(
        mem1.data(), mem1.size(), 16.0f / 9.0f, adapter.widescreen.perspective_aspect_const_addrs);
    CHECK(res_16x9.patched_count == 2u);
    CHECK(res_16x9.main_patched);
    CHECK(res_16x9.light_patched);
    CHECK_NEAR(read_be_f32(vj::kGvfj08PerspAspectMainVa),  16.0f / 9.0f, 1e-5f);
    CHECK_NEAR(read_be_f32(vj::kGvfj08PerspAspectLightVa), 16.0f / 9.0f, 1e-5f);

    // Re-patch live to 21:9 (simulating runtime aspect switch)
    const auto res_21x9 = vj::apply_card1_widescreen_aspect_patch_mem1(
        mem1.data(), mem1.size(), 21.0f / 9.0f, adapter.widescreen.perspective_aspect_const_addrs);
    CHECK(res_21x9.patched_count == 2u);
    CHECK_NEAR(read_be_f32(vj::kGvfj08PerspAspectMainVa),  21.0f / 9.0f, 1e-5f);
    CHECK_NEAR(read_be_f32(vj::kGvfj08PerspAspectLightVa), 21.0f / 9.0f, 1e-5f);

    // Re-patch back to native 4:3
    const auto res_4x3 = vj::apply_card1_widescreen_aspect_patch_mem1(
        mem1.data(), mem1.size(), 4.0f / 3.0f, adapter.widescreen.perspective_aspect_const_addrs);
    CHECK(res_4x3.patched_count == 2u);
    CHECK_NEAR(read_be_f32(vj::kGvfj08PerspAspectMainVa),  4.0f / 3.0f, 1e-5f);
    CHECK_NEAR(read_be_f32(vj::kGvfj08PerspAspectLightVa), 4.0f / 3.0f, 1e-5f);
}

void test_slow_mach_zoom_cel_vfx_vs_hud_isolation() {
    const uint32_t quad_idx[6] = {0u, 1u, 2u, 0u, 2u, 3u};
    const vj::GXVertex full_512x448[4] = {
        {{0.0f,   0.0f,   0.0f}, {}, {}, {}},
        {{512.0f, 0.0f,   0.0f}, {}, {}, {}},
        {{512.0f, 448.0f, 0.0f}, {}, {}, {}},
        {{0.0f,   448.0f, 0.0f}, {}, {}, {}}
    };
    const vj::GXVertex bottom_sprocket_strip[4] = {
        {{0.0f,   392.0f, 0.0f}, {}, {}, {}},
        {{512.0f, 392.0f, 0.0f}, {}, {}, {}},
        {{512.0f, 448.0f, 0.0f}, {}, {}, {}},
        {{0.0f,   448.0f, 0.0f}, {}, {}, {}}
    };
    const vj::GXVertex vfx_gauge_hud[4] = {
        {{24.0f,  16.0f, 0.0f}, {}, {}, {}},
        {{220.0f, 16.0f, 0.0f}, {}, {}, {}},
        {{220.0f, 52.0f, 0.0f}, {}, {}, {}},
        {{24.0f,  52.0f, 0.0f}, {}, {}, {}}
    };

    auto make_base_ortho = []() {
        vj::GXDrawBatch b{};
        b.proj_type    = 1u;
        b.index_offset = 0u;
        b.index_count  = 6u;
        b.z_enable     = false;
        b.z_write      = false;
        vj::fill_ortho_rect(b.proj_mtx, 0.0f, 0.0f, 512.0f, 448.0f);
        return b;
    };

    // 1. Slow VFX: textured repeating film-sprocket strip along bottom edge (0..512, 392..448)
    {
        auto b = make_base_ortho();
        b.has_texture    = true;
        b.blend_type     = 1u;
        b.texture.format = vj::GX_TF_IA8;
        b.texture.width  = 64u;
        b.texture.height = 56u;
        b.texture.wrap_s = 1u; // REPEAT
        CHECK(vj::is_fullwidth_vfx_film_mask_quad(b, bottom_sprocket_strip, 4u, quad_idx, 6u, 0.0f, 0.0f, 512.0f, 448.0f));
        CHECK(vj::classify_ortho_vfx_batch(b, bottom_sprocket_strip, 4u, quad_idx, 6u, 0.0f, 0.0f, 512.0f, 448.0f)
              == vj::VfxOrthoBatchKind::SlowFilmMaskStrip);
        CHECK(vj::should_ortho_batch_fill_efb(b, bottom_sprocket_strip, 4u, quad_idx, 6u, 0.0f, 0.0f, 512.0f, 448.0f));
    }

    // 2. Mach Speed VFX: fullscreen 512x448 RGBA8 & 256x224 RGB565 afterimage / speedline EFB copy
    {
        auto b_full = make_base_ortho();
        b_full.has_texture    = true;
        b_full.blend_type     = 1u;
        b_full.texture.format = vj::GX_TF_RGBA8;
        b_full.texture.width  = 512u;
        b_full.texture.height = 448u;
        CHECK(vj::classify_ortho_vfx_batch(b_full, full_512x448, 4u, quad_idx, 6u, 0.0f, 0.0f, 512.0f, 448.0f)
              == vj::VfxOrthoBatchKind::MachAfterimageOrSpeedline);
        CHECK(vj::should_ortho_batch_fill_efb(b_full, full_512x448, 4u, quad_idx, 6u, 0.0f, 0.0f, 512.0f, 448.0f));

        auto b_half = make_base_ortho();
        b_half.has_texture    = true;
        b_half.blend_type     = 1u;
        b_half.texture.format = vj::GX_TF_RGB565;
        b_half.texture.width  = 256u;
        b_half.texture.height = 224u;
        CHECK(vj::should_ortho_batch_fill_efb(b_half, full_512x448, 4u, quad_idx, 6u, 0.0f, 0.0f, 512.0f, 448.0f));
    }

    // 3. Zoom VFX: fullscreen circular spotlight iris mask (128x128 IA8 alpha-blended)
    {
        auto b_zoom = make_base_ortho();
        b_zoom.has_texture    = true;
        b_zoom.blend_type     = 1u;
        b_zoom.texture.format = vj::GX_TF_IA8;
        b_zoom.texture.width  = 128u;
        b_zoom.texture.height = 128u;
        CHECK(vj::classify_ortho_vfx_batch(b_zoom, full_512x448, 4u, quad_idx, 6u, 0.0f, 0.0f, 512.0f, 448.0f)
              == vj::VfxOrthoBatchKind::ZoomSpotlightMask);
        CHECK(vj::should_ortho_batch_fill_efb(b_zoom, full_512x448, 4u, quad_idx, 6u, 0.0f, 0.0f, 512.0f, 448.0f));
    }

    // 4. Cel-Shading outline post-process pass (512x448 RGBA8 subtractive blend)
    {
        auto b_cel = make_base_ortho();
        b_cel.has_texture    = true;
        b_cel.blend_type     = 1u;
        b_cel.blend_subtract = true;
        b_cel.texture.format = vj::GX_TF_RGBA8;
        b_cel.texture.width  = 512u;
        b_cel.texture.height = 448u;
        CHECK(vj::classify_ortho_vfx_batch(b_cel, full_512x448, 4u, quad_idx, 6u, 0.0f, 0.0f, 512.0f, 448.0f)
              == vj::VfxOrthoBatchKind::CelOutlinePostPass);
        CHECK(vj::should_ortho_batch_fill_efb(b_cel, full_512x448, 4u, quad_idx, 6u, 0.0f, 0.0f, 512.0f, 448.0f));
    }

    // 5. Negative protections: 2D HUD (HP/VFX gauge) AND opaque/CI8 4:3 title art cards MUST stay in centered 4:3 safe zone
    {
        auto b_hud = make_base_ortho();
        b_hud.has_texture    = true;
        b_hud.blend_type     = 1u;
        b_hud.texture.format = vj::GX_TF_RGBA8;
        b_hud.texture.width  = 256u;
        b_hud.texture.height = 64u;
        CHECK(vj::classify_ortho_vfx_batch(b_hud, vfx_gauge_hud, 4u, quad_idx, 6u, 0.0f, 0.0f, 512.0f, 448.0f)
              == vj::VfxOrthoBatchKind::HudSafeZone2D);
        CHECK(!vj::should_ortho_batch_fill_efb(b_hud, vfx_gauge_hud, 4u, quad_idx, 6u, 0.0f, 0.0f, 512.0f, 448.0f));

        // Opaque 512x448 title/menu card (blend_type == 0) must NOT stretch to 16:9/21:9
        auto b_title_opaque = make_base_ortho();
        b_title_opaque.has_texture    = true;
        b_title_opaque.blend_type     = 0u;
        b_title_opaque.texture.format = vj::GX_TF_RGBA8;
        b_title_opaque.texture.width  = 512u;
        b_title_opaque.texture.height = 448u;
        CHECK(!vj::should_ortho_batch_fill_efb(b_title_opaque, full_512x448, 4u, quad_idx, 6u, 0.0f, 0.0f, 512.0f, 448.0f));

        // Blended paletted CI8/CMPR 4:3 art banner must NOT stretch to 16:9/21:9
        auto b_ci8_card = make_base_ortho();
        b_ci8_card.has_texture    = true;
        b_ci8_card.blend_type     = 1u;
        b_ci8_card.texture.format = vj::GX_TF_C8;
        b_ci8_card.texture.width  = 512u;
        b_ci8_card.texture.height = 448u;
        CHECK(!vj::should_ortho_batch_fill_efb(b_ci8_card, full_512x448, 4u, quad_idx, 6u, 0.0f, 0.0f, 512.0f, 448.0f));
    }
}

} // namespace

int main() {
    test_bp_alpha_compare_zcomploc_cmode0_and_konst();
    test_symmetric_512x448_widescreen_and_vfx_mask();
    test_yuy2_odd_width_bounds_guard();
    test_card1_widescreen_dual_aspect_hotpatch();
    test_slow_mach_zoom_cel_vfx_vs_hud_isolation();

    if (g_failures == 0) {
        std::cout << "[PASS] test_gx_widescreen_integration: all checks passed.\n";
        return 0;
    }
    std::cerr << "[FAIL] test_gx_widescreen_integration: " << g_failures << " failure(s).\n";
    return 1;
}
