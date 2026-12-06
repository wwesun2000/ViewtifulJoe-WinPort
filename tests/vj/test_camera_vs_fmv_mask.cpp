#define VJ_HAS_GFX 1

#include "vj_gx_fifo.hpp"
#include "vj_host_common.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

int g_failures = 0;

#define CHECK(expr) \
    do { \
        if (!(expr)) { \
            std::fprintf(stderr, "[FAIL] line %d: %s\n", __LINE__, #expr); \
            ++g_failures; \
        } \
    } while (false)

constexpr bool near_f(float a, float b, float eps = 1e-4f) noexcept {
    return (a >= b ? (a - b) : (b - a)) <= eps;
}

void make_gc_perspective_mtx(float out[4][4], float fovy_deg, float aspect, float near_z, float far_z) noexcept {
    std::memset(out, 0, 16u * sizeof(float));
    const float rad = fovy_deg * 3.14159265358979323846f / 180.0f;
    const float cot = 1.0f / std::tan(rad * 0.5f);
    out[0][0] = cot / aspect;
    out[1][1] = cot;
    out[2][2] = -near_z / (far_z - near_z);
    out[2][3] = -(far_z * near_z) / (far_z - near_z);
    out[3][2] = -1.0f;
}

void make_gc_ortho_mtx(float out[4][4], float l, float r, float t, float b, float n, float f) noexcept {
    std::memset(out, 0, 16u * sizeof(float));
    out[0][0] =  2.0f / (r - l);
    out[0][3] = -(r + l) / (r - l);
    out[1][1] =  2.0f / (t - b);
    out[1][3] = -(t + b) / (t - b);
    out[2][2] = -1.0f / (f - n);
    out[2][3] = -f / (f - n);
    out[3][3] =  1.0f;
}

void push_be32(std::vector<uint8_t>& buf, uint32_t v) {
    buf.push_back(static_cast<uint8_t>((v >> 24u) & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 16u) & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
    buf.push_back(static_cast<uint8_t>(v & 0xFFu));
}

void push_f32_be(std::vector<uint8_t>& buf, float f) {
    push_be32(buf, vj::float_to_ieee754_u32(f));
}

void push_cp_reg(std::vector<uint8_t>& buf, uint8_t reg, uint32_t val) {
    buf.push_back(0x08u);
    buf.push_back(reg);
    push_be32(buf, val);
}

void push_simple_triangle(std::vector<uint8_t>& buf) {
    push_cp_reg(buf, 0x50u, 1u << 9u);
    push_cp_reg(buf, 0x60u, 0u);
    push_cp_reg(buf, 0x70u, 1u | (4u << 1u));
    push_cp_reg(buf, 0x80u, 0u);
    push_cp_reg(buf, 0x90u, 0u);

    buf.push_back(0x90u);
    buf.push_back(0x00u);
    buf.push_back(0x03u);
    const float verts[9] = {
        -1.0f, -1.0f, -5.0f,
         1.0f, -1.0f, -5.0f,
         0.0f,  1.0f, -5.0f
    };
    for (float v : verts) {
        push_f32_be(buf, v);
    }
}

void test_custom_3d_cutscene_projection_widening() {
    vj::runtime::Memory mem{};
    vj::runtime::VjGxFifoDecoder dec;

    // 1. Stage 1 verified 50.0 deg 4:3 perspective camera (near=1.0, far=100000.0)
    float custom_43[4][4]{};
    make_gc_perspective_mtx(custom_43, 50.0f, 4.0f / 3.0f, 1.0f, 100000.0f);
    const float expected_m11 = custom_43[1][1];
    const float expected_m00_16_9 = custom_43[0][0] * ((4.0f / 3.0f) / (16.0f / 9.0f));
    const float expected_m00_21_9 = custom_43[0][0] * ((4.0f / 3.0f) / (21.0f / 9.0f));

    dec.set_presentation_surface(vj::PresentationSurfaceKind::RealtimeCutscene3D);
    dec.set_target_aspect_ratio(16.0f / 9.0f);
    dec.set_raw_projection_mtx44(custom_43, 0u);

    std::vector<uint8_t> fifo;
    push_simple_triangle(fifo);
    dec.push_fifo_bytes(fifo.data(), fifo.size(), mem);

    const vj::GXFrameData frame16 = dec.take_frame(0x000000FFu, 0u);
    CHECK(frame16.draw_batches.size() == 1u);
    CHECK(frame16.draw_batches[0].proj_type == 0u);
    CHECK(near_f(frame16.draw_batches[0].proj_mtx[1][1], expected_m11));
    CHECK(near_f(frame16.draw_batches[0].proj_mtx[0][0], expected_m00_16_9));
    CHECK(near_f(vj::infer_perspective_matrix_aspect(frame16.draw_batches[0].proj_mtx), 16.0f / 9.0f, 1e-3f));
    CHECK(dec.stats().custom_3d_proj_widened == 1ull);

    const auto a50 = dec.last_projection_analysis();
    CHECK(a50.kind == vj::runtime::GxProjectionClass::MainCamera3D && a50.widened);
    CHECK(near_f(a50.fovy_deg, 50.0f, 0.05f));
    CHECK(near_f(a50.near_z, 1.0f, 1e-2f));
    CHECK(near_f(a50.far_z, 100000.0f, 10.0f));
    CHECK(near_f(dec.stats().last_camera_fovy_deg, 50.0f, 0.05f));

    // 2. 21:9 ultrawide FOV expansion
    dec.set_target_aspect_ratio(21.0f / 9.0f);
    dec.set_raw_projection_mtx44(custom_43, 0u);
    dec.push_fifo_bytes(fifo.data(), fifo.size(), mem);
    const vj::GXFrameData frame21 = dec.take_frame(0x000000FFu, 0u);
    CHECK(frame21.draw_batches.size() == 1u);
    CHECK(near_f(frame21.draw_batches[0].proj_mtx[1][1], expected_m11));
    CHECK(near_f(frame21.draw_batches[0].proj_mtx[0][0], expected_m00_21_9));
    CHECK(near_f(vj::infer_perspective_matrix_aspect(frame21.draw_batches[0].proj_mtx), 21.0f / 9.0f, 1e-3f));

    // 3. Anti-double-widening guard: Card 1 hot-patched 16:9 matrix must NOT be scaled twice
    float patched_16_9[4][4]{};
    make_gc_perspective_mtx(patched_16_9, 50.0f, 16.0f / 9.0f, 1.0f, 100000.0f);
    dec.set_target_aspect_ratio(16.0f / 9.0f);
    dec.set_raw_projection_mtx44(patched_16_9, 0u);
    const uint64_t prev_widened = dec.stats().custom_3d_proj_widened;
    dec.push_fifo_bytes(fifo.data(), fifo.size(), mem);
    const vj::GXFrameData frame_no_double = dec.take_frame(0x000000FFu, 0u);
    CHECK(frame_no_double.draw_batches.size() == 1u);
    CHECK(near_f(frame_no_double.draw_batches[0].proj_mtx[0][0], patched_16_9[0][0]));
    CHECK(dec.stats().custom_3d_proj_widened == prev_widened);
    CHECK(dec.last_projection_analysis().kind == vj::runtime::GxProjectionClass::AlreadyWidened3D);
}

void test_zoom_32deg_and_shadow_reflection_ortho_protection() {
    vj::runtime::Memory mem{};
    vj::runtime::VjGxFifoDecoder dec;
    dec.set_presentation_surface(vj::PresentationSurfaceKind::Live3DGameplay);
    dec.set_target_aspect_ratio(16.0f / 9.0f);

    std::vector<uint8_t> fifo;
    push_simple_triangle(fifo);

    // 1. VFX Zoom close-up camera (32.0 deg vertical FOV, 4:3 native -> cleanly widened to 16:9)
    float zoom_32[4][4]{};
    make_gc_perspective_mtx(zoom_32, 32.0f, 4.0f / 3.0f, 2.0f, 20000.0f);
    dec.set_raw_projection_mtx44(zoom_32, 0u);
    dec.push_fifo_bytes(fifo.data(), fifo.size(), mem);
    const vj::GXFrameData f_zoom = dec.take_frame(0x000000FFu, 0u);
    CHECK(f_zoom.draw_batches.size() == 1u);
    CHECK(near_f(f_zoom.draw_batches[0].proj_mtx[1][1], zoom_32[1][1]));
    CHECK(near_f(f_zoom.draw_batches[0].proj_mtx[0][0], zoom_32[0][0] * 0.75f));
    const auto a_zoom = dec.last_projection_analysis();
    CHECK(a_zoom.kind == vj::runtime::GxProjectionClass::MainCamera3D && a_zoom.widened);
    CHECK(near_f(a_zoom.fovy_deg, 32.0f, 0.05f));
    CHECK(near_f(a_zoom.near_z, 2.0f, 1e-2f));
    CHECK(near_f(a_zoom.far_z, 20000.0f, 5.0f));

    // 2. Shadow orthographic projection (e.g. directional shadow map) -> MUST NOT be widened
    float shadow_ortho[4][4]{};
    make_gc_ortho_mtx(shadow_ortho, -128.0f, 128.0f, 128.0f, -128.0f, 1.0f, 500.0f);
    const uint64_t widened_before = dec.stats().custom_3d_proj_widened;
    dec.set_raw_projection_mtx44(shadow_ortho, 1u);
    dec.push_fifo_bytes(fifo.data(), fifo.size(), mem);
    const vj::GXFrameData f_ortho = dec.take_frame(0x000000FFu, 0u);
    CHECK(f_ortho.draw_batches.size() == 1u && f_ortho.draw_batches[0].proj_type == 1u);
    CHECK(near_f(f_ortho.draw_batches[0].proj_mtx[0][0], shadow_ortho[0][0]));
    CHECK(dec.stats().custom_3d_proj_widened == widened_before);
    CHECK(dec.stats().ortho_2d_proj_count >= 1ull);
    CHECK(dec.last_projection_analysis().kind == vj::runtime::GxProjectionClass::Ortho2DUI);

    // 3. 1:1 square perspective projected light / shadow frustum (C_MTXLightPerspective, aspect=1.0) -> MUST NOT be widened
    float light_square[4][4]{};
    make_gc_perspective_mtx(light_square, 45.0f, 1.0f, 1.0f, 1000.0f);
    dec.set_raw_projection_mtx44(light_square, 0u);
    dec.push_fifo_bytes(fifo.data(), fifo.size(), mem);
    const vj::GXFrameData f_light = dec.take_frame(0x000000FFu, 0u);
    CHECK(f_light.draw_batches.size() == 1u);
    CHECK(near_f(f_light.draw_batches[0].proj_mtx[0][0], light_square[0][0]));
    CHECK(dec.stats().custom_3d_proj_widened == widened_before);
    CHECK(dec.stats().shadow_or_light_proj_skipped == 1ull);
    CHECK(dec.last_projection_analysis().kind == vj::runtime::GxProjectionClass::ShadowOrLightMap);

    // 4. Mirrored / reflection matrix (negative m00) -> MUST NOT be widened
    float refl[4][4]{};
    make_gc_perspective_mtx(refl, 50.0f, 4.0f / 3.0f, 1.0f, 5000.0f);
    refl[0][0] = -refl[0][0];
    dec.set_raw_projection_mtx44(refl, 0u);
    dec.push_fifo_bytes(fifo.data(), fifo.size(), mem);
    const vj::GXFrameData f_refl = dec.take_frame(0x000000FFu, 0u);
    CHECK(f_refl.draw_batches.size() == 1u);
    CHECK(near_f(f_refl.draw_batches[0].proj_mtx[0][0], refl[0][0]));
    CHECK(dec.stats().custom_3d_proj_widened == widened_before);
    CHECK(dec.stats().reflection_proj_skipped == 1ull);
    CHECK(dec.last_projection_analysis().kind == vj::runtime::GxProjectionClass::ReflectionOrMirrored);

    // 5. Non-standard p[3][2] != -1.0f precision guard -> MUST NOT be widened
    float bad_p32[4][4]{};
    make_gc_perspective_mtx(bad_p32, 50.0f, 4.0f / 3.0f, 1.0f, 5000.0f);
    bad_p32[3][2] = -0.95f;
    dec.set_raw_projection_mtx44(bad_p32, 0u);
    dec.push_fifo_bytes(fifo.data(), fifo.size(), mem);
    const vj::GXFrameData f_bad = dec.take_frame(0x000000FFu, 0u);
    CHECK(f_bad.draw_batches.size() == 1u);
    CHECK(near_f(f_bad.draw_batches[0].proj_mtx[0][0], bad_p32[0][0]));
    CHECK(dec.stats().custom_3d_proj_widened == widened_before);
    CHECK(dec.last_projection_analysis().kind == vj::runtime::GxProjectionClass::Unknown);
}

void test_fmv_4_3_pillarbox_mask_and_3d_isolation() {
    const vj::MaskedPillarboxViewport vp16 = vj::compute_masked_4_3_viewport(1920u, 1080u);
    CHECK(vp16.has_pillarbox_masks);
    CHECK(near_f(vp16.content_vp.x, 240.0f));
    CHECK(near_f(vp16.content_vp.width, 1440.0f));
    CHECK(near_f(vp16.content_vp.height, 1080.0f));
    CHECK(near_f(vp16.left_mask_bar.x, 0.0f) && near_f(vp16.left_mask_bar.width, 240.0f));
    CHECK(near_f(vp16.right_mask_bar.x, 1680.0f) && near_f(vp16.right_mask_bar.width, 240.0f));
    CHECK(vp16.scissor[0] == 240u && vp16.scissor[2] == 1440u && vp16.scissor[3] == 1080u);

    const vj::MaskedPillarboxViewport vp21 = vj::compute_masked_4_3_viewport(2560u, 1080u);
    CHECK(vp21.has_pillarbox_masks);
    CHECK(near_f(vp21.content_vp.x, 560.0f));
    CHECK(near_f(vp21.content_vp.width, 1440.0f));
    CHECK(near_f(vp21.left_mask_bar.width, 560.0f));
    CHECK(near_f(vp21.right_mask_bar.x, 2000.0f) && near_f(vp21.right_mask_bar.width, 560.0f));

    const vj::MaskedPillarboxViewport vp43 = vj::compute_masked_4_3_viewport(1280u, 960u);
    CHECK(!vp43.has_pillarbox_masks);
    CHECK(near_f(vp43.content_vp.x, 0.0f) && near_f(vp43.content_vp.width, 1280.0f));

    const vj::HostViewportRect fmv_vp = vj::resolve_surface_viewport(
        vj::PresentationSurfaceKind::PrerenderedFmvMovie, vj::AspectRatioMode::Widescreen_16_9, 1920u, 1080u);
    const vj::HostViewportRect live_vp = vj::resolve_surface_viewport(
        vj::PresentationSurfaceKind::Live3DGameplay, vj::AspectRatioMode::Widescreen_16_9, 1920u, 1080u);
    CHECK(near_f(fmv_vp.width, 1440.0f) && near_f(fmv_vp.x, 240.0f));
    CHECK(near_f(live_vp.width, 1920.0f) && near_f(live_vp.x, 0.0f));

    // FMV surface must NOT widen a 4:3 perspective matrix in either helper or VjGxFifoDecoder
    float raw_43[4][4]{};
    make_gc_perspective_mtx(raw_43, 50.0f, 4.0f / 3.0f, 1.0f, 50000.0f);
    const auto fmv_frustum = vj::compute_true_widescreen_frustum(
        raw_43, 0u, 16.0f / 9.0f, vj::PresentationSurfaceKind::PrerenderedFmvMovie);
    CHECK(!fmv_frustum.widened);
    CHECK(near_f(fmv_frustum.proj[0][0], raw_43[0][0]));

    vj::runtime::Memory mem{};
    vj::runtime::VjGxFifoDecoder dec;
    dec.set_presentation_surface(vj::PresentationSurfaceKind::PrerenderedFmvMovie);
    dec.set_target_aspect_ratio(16.0f / 9.0f);
    dec.set_raw_projection_mtx44(raw_43, 0u);
    std::vector<uint8_t> fifo;
    push_simple_triangle(fifo);
    dec.push_fifo_bytes(fifo.data(), fifo.size(), mem);
    const vj::GXFrameData f_fmv = dec.take_frame(0x000000FFu, 0u);
    CHECK(f_fmv.draw_batches.size() == 1u);
    CHECK(near_f(f_fmv.draw_batches[0].proj_mtx[0][0], raw_43[0][0]));
    CHECK(dec.last_projection_analysis().kind == vj::runtime::GxProjectionClass::FmvOrFixedCard);
}

void test_fifo_draw_coalescing() {
    vj::runtime::Memory mem;
    vj::runtime::VjGxFifoDecoder dec;
    std::vector<uint8_t> fifo;
    push_simple_triangle(fifo);
    const auto draw = [&] { dec.push_fifo_bytes(fifo.data(), fifo.size(), mem); };

    float proj[4][4]{};
    make_gc_perspective_mtx(proj, 50.0f, 4.0f / 3.0f, 1.0f, 1000.0f);
    dec.set_raw_projection_mtx44(proj, 0u);
    draw();
    draw();

    // A new scissor rectangle requires another draw despite identical projection and TEV.
    std::vector<uint8_t> scissor{0x61u};
    push_be32(scissor, (0x20u << 24) | (342u << 12) | 342u);
    scissor.push_back(0x61u);
    push_be32(scissor, (0x21u << 24) | ((342u + 99u) << 12) | (342u + 99u));
    dec.push_fifo_bytes(scissor.data(), scissor.size(), mem);
    draw();
    draw();

    const auto perspective = dec.take_frame(0x000000FFu, 0u);
    CHECK(perspective.draw_batches.size() == 2u);
    if (perspective.draw_batches.size() == 2u) {
        CHECK(perspective.draw_batches[0].index_offset == 0u && perspective.draw_batches[0].index_count == 6u);
        CHECK(perspective.draw_batches[1].index_offset == 6u && perspective.draw_batches[1].index_count == 6u);
        CHECK(perspective.draw_batches[0].scissor[2] != perspective.draw_batches[1].scissor[2]);
    }
    const std::vector<uint32_t> expected_indices{0u, 1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 9u, 10u, 11u};
    CHECK(perspective.indices == expected_indices);
    CHECK(dec.stats().total_draw_calls == 4u);

    make_gc_ortho_mtx(proj, 0.0f, 512.0f, 0.0f, 448.0f, 0.0f, 1.0f);
    dec.set_raw_projection_mtx44(proj, 1u);
    draw();
    draw();
    CHECK(dec.take_frame(0x000000FFu, 0u).draw_batches.size() == 2u);
}

} // namespace

int main() {
    test_custom_3d_cutscene_projection_widening();
    test_zoom_32deg_and_shadow_reflection_ortho_protection();
    test_fmv_4_3_pillarbox_mask_and_3d_isolation();
    test_fifo_draw_coalescing();

    if (g_failures != 0) {
        std::fprintf(stderr, "[FAIL] test_camera_vs_fmv_mask: %d failure(s).\n", g_failures);
        return 1;
    }
    std::printf("[PASS] test_camera_vs_fmv_mask: all checks passed.\n");
    return 0;
}
