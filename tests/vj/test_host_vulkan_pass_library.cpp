#include "gfx/vj_host_vulkan_pass_library.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

int g_assertions = 0;

void require_true(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expr);
        std::exit(1);
    }
}

#define CHECK(expr) require_true((expr), #expr, __LINE__)

} // namespace

int main() {
    using namespace vj::gfx;

    // 1. Cel outline constants & CCW lock
    CHECK(VjHostVulkanPassLibrary::cel_outline_depth_bias_constant() == -8.0f);
    CHECK(VjHostVulkanPassLibrary::cel_outline_depth_bias_slope() == -0.5f);
    CHECK(VjHostVulkanPassLibrary::preserves_ccw_front_face());
    CHECK(std::fabs(VjHostVulkanPassLibrary::fxaa_subpix_quality() - 0.25f) < 1e-6f);
    CHECK(std::fabs(VjHostVulkanPassLibrary::fxaa_edge_threshold() - 0.166f) < 1e-6f);

    // 2. Dynamic pipeline key routing & blend route classification
    vj::GXDrawBatch opaque_b{};
    opaque_b.blend_type = 0u;
    opaque_b.z_enable = true;
    opaque_b.z_func = 3u;
    CHECK(VjHostVulkanPassLibrary::classify_blend_route(opaque_b) == HostVkBlendRoute::Opaque);
    CHECK(VjHostVulkanPassLibrary::can_use_prebuilt_pipeline(opaque_b));
    CHECK(VjHostVulkanPassLibrary::compute_color_write_mask(opaque_b) == 0x0Fu);

    vj::GXDrawBatch alpha_b = opaque_b;
    alpha_b.blend_type = 1u;
    alpha_b.blend_src = 4u;
    alpha_b.blend_dst = 5u;
    CHECK(VjHostVulkanPassLibrary::classify_blend_route(alpha_b) == HostVkBlendRoute::AlphaStandard);
    CHECK(VjHostVulkanPassLibrary::can_use_prebuilt_pipeline(alpha_b));

    vj::GXDrawBatch add_b = opaque_b;
    add_b.blend_type = 1u;
    add_b.blend_src = 4u;
    add_b.blend_dst = 1u;
    CHECK(VjHostVulkanPassLibrary::classify_blend_route(add_b) == HostVkBlendRoute::Additive);
    CHECK(VjHostVulkanPassLibrary::can_use_prebuilt_pipeline(add_b));

    vj::GXDrawBatch sub_b = opaque_b;
    sub_b.blend_subtract = true;
    CHECK(VjHostVulkanPassLibrary::classify_blend_route(sub_b) == HostVkBlendRoute::Subtract);
    CHECK(!VjHostVulkanPassLibrary::can_use_prebuilt_pipeline(sub_b));

    vj::GXDrawBatch cel_b = opaque_b;
    cel_b.proj_type = 0u;
    cel_b.cull_mode = 1u;
    cel_b.tev_mode = 4u;
    CHECK(VjHostVulkanPassLibrary::is_cel_outline_pass(cel_b));
    CHECK(!VjHostVulkanPassLibrary::can_use_prebuilt_pipeline(cel_b));

    const uint64_t key_opaque = VjHostVulkanPassLibrary::make_pipeline_key(2u, 2u, opaque_b);
    const uint64_t key_cel = VjHostVulkanPassLibrary::make_pipeline_key(1u, 2u, cel_b);
    CHECK(key_opaque != key_cel);
    CHECK((key_cel & (1ULL << 18u)) != 0ull);
    CHECK((key_opaque & (1ULL << 18u)) == 0ull);

    // 3. GX -> Vulkan compare op & blend factor mappings
    CHECK(VjHostVulkanPassLibrary::gx_zfunc_to_vk_compare_op(3u) == 3u);
    CHECK(VjHostVulkanPassLibrary::gx_blend_factor_to_vk_color(2u, true) == 4u);
    CHECK(VjHostVulkanPassLibrary::gx_blend_factor_to_vk_color(2u, false) == 2u);
    CHECK(VjHostVulkanPassLibrary::gx_blend_factor_to_vk_alpha(2u, true) == 8u);
    CHECK(VjHostVulkanPassLibrary::gx_blend_factor_to_vk_alpha(4u, true) == 6u);

    // 4. Alpha compare UBO packing
    vj::GXAlphaCompareState ac{};
    uint32_t ac_enable = 1u;
    float ac_ref = 1.0f;
    VjHostVulkanPassLibrary::pack_alpha_compare_constants(ac, ac_enable, ac_ref);
    CHECK(ac_enable == 0u);
    CHECK(ac_ref == 0.0f);

    ac.comp0 = vj::GX_CMP_GEQUAL;
    ac.ref0 = 128u;
    ac.op = vj::GX_AOP_AND;
    ac.comp1 = vj::GX_CMP_ALWAYS;
    VjHostVulkanPassLibrary::pack_alpha_compare_constants(ac, ac_enable, ac_ref);
    CHECK((ac_enable & (1u << 31u)) != 0u);
    CHECK(std::fabs(ac_ref - (128.0f / 255.0f)) < 1e-5f);

    // 5. EFB copy invalidation generation tracking
    VjHostVulkanPassLibrary lib({1024ull, 256ull});
    lib.register_efb_copy_target(0x01200000u);
    CHECK(lib.is_efb_copy_target(0x01200000u));
    CHECK(lib.registered_efb_copy_target_count() == 1u);
    CHECK(lib.efb_copy_generation() == 0ull);

    lib.invalidate_efb_copy_texture_cache(0x01200000u);
    CHECK(lib.efb_copy_generation() == 1ull);
    CHECK(lib.efb_copy_invalidation_count() == 1ull);
    CHECK(lib.efb_target_generation(0x01200000u) == 1ull);

    lib.invalidate_efb_copy_texture_cache(0u);
    CHECK(lib.efb_copy_generation() == 2ull);
    CHECK(lib.efb_copy_invalidation_count() == 2ull);
    CHECK(lib.efb_target_generation(0x01200000u) == 2ull);

    // 6. UBO ring alignment & wrap-around
    CHECK(VjHostVulkanPassLibrary::align_up(100ull, 256ull) == 256ull);
    CHECK(VjHostVulkanPassLibrary::align_up(512ull, 256ull) == 512ull);
    const HostVkUboSlice s0 = lib.allocate_ubo_slice(300ull); // aligned 512 -> [0..512)
    CHECK(s0.valid && !s0.wrapped && s0.offset_bytes == 0ull && s0.aligned_size == 512ull);
    const HostVkUboSlice s1 = lib.allocate_ubo_slice(300ull); // aligned 512 -> [512..1024)
    CHECK(s1.valid && !s1.wrapped && s1.offset_bytes == 512ull);
    const HostVkUboSlice s2 = lib.allocate_ubo_slice(128ull); // wraps -> [0..256)
    CHECK(s2.valid && s2.wrapped && s2.offset_bytes == 0ull && lib.ubo_ring_wraps() == 1ull);

    // 7. Edge-clamped L10n overlay quad builder
    const HostVkL10nQuadPacket quad = VjHostVulkanPassLibrary::build_l10n_overlay_quad(
        600.0f, 460.0f, 120.0f, 40.0f, 640.0f, 480.0f, 0xFFCC00FFu
    );
    CHECK(std::fabs(quad.clamped_x - 520.0f) < 1e-4f);
    CHECK(std::fabs(quad.clamped_y - 440.0f) < 1e-4f);
    CHECK(quad.indices[5] == 3u);

    // 8. Vertex layout interning, pipeline cache roundtrip, and lossless PNG/BMP export
    VtxFmtLayoutKey vkey{};
    const VtxFmtCompiledDecl& decl = lib.intern_vertex_layout(vkey);
    CHECK(decl.compatible_48b);
    CHECK(lib.vertex_cache_stats().cached_decls == 1u);

    const std::filesystem::path tmp_dir = std::filesystem::temp_directory_path();
    const std::filesystem::path cache_path = tmp_dir / "vj_test_vk_pipe_cache.bin";
    const std::filesystem::path png_path = tmp_dir / "vj_test_vk_shot.png";
    const std::filesystem::path bmp_path = tmp_dir / "vj_test_vk_shot.bmp";

    VkPipeCacheDeviceIdentity dev{};
    dev.vendor_id = 0x10DEu;
    dev.device_id = 0x2684u;
    dev.uuid = {1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 9u, 10u, 11u, 12u, 13u, 14u, 15u, 16u};
    const std::vector<uint8_t> payload = {0xAAu, 0xBBu, 0xCCu, 0xDDu};
    std::string io_err;
    CHECK(VjHostVulkanPassLibrary::save_pipeline_cache(cache_path, dev, payload, io_err));
    const VkPipeCacheLoadResult loaded = VjHostVulkanPassLibrary::load_pipeline_cache(cache_path, dev);
    CHECK(loaded.status == VkPipeCacheStatus::Ok);
    CHECK(loaded.header.vendor_id == 0x10DEu);

    const std::vector<uint8_t> rgba(4u * 4u * 4u, uint8_t{0x80u});
    CHECK(VjHostVulkanPassLibrary::export_screenshot_png(png_path, 4u, 4u, ShotWriterPixelFormat::Rgba8, rgba, io_err));
    CHECK(VjHostVulkanPassLibrary::export_screenshot_bmp(bmp_path, 4u, 4u, ShotWriterPixelFormat::Rgba8, ShotWriterBmpDepth::Bpp24, rgba, io_err));

    std::error_code ec;
    std::filesystem::remove(cache_path, ec);
    std::filesystem::remove(png_path, ec);
    std::filesystem::remove(bmp_path, ec);

    std::printf("ALL %d ASSERTIONS PASSED (test_host_vulkan_pass_library)\n", g_assertions);
    return 0;
}
