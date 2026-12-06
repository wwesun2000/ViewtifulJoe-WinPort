#include "../../src/l10n/vj_l10n_atlas_batch_renderer.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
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

} // namespace

int main() {
    using namespace vj::l10n;

    AtlasBatchConfig cfg{};
    cfg.viewport_w        = 640.0f;
    cfg.viewport_h        = 480.0f;
    cfg.shadow_offset_x   = 2.0f;
    cfg.shadow_offset_y   = 3.0f;
    cfg.outline_expand_px = 1.5f;
    cfg.emit_drop_shadow  = true;
    cfg.emit_ink_outline  = true;

    VjL10nAtlasBatchRenderer renderer(cfg);

    AtlasBatchItemInput item{};
    item.origin_x     = 32.0f;
    item.origin_y     = 400.0f;
    item.fill_rgba    = 0xFFCC00FFu; // Comic gold
    item.outline_rgba = 0x101014FFu; // Comic black ink
    item.shadow_rgba  = 0x000000A0u;
    item.glyphs = {
        {0x4E2Du, 0.0f, 0.0f, 0.25f, 0.25f, 24.0f, 24.0f, 26.0f},
        {0x6587u, -0.2f, 0.25f, 1.3f, 0.50f, 24.0f, 24.0f, 26.0f} // Out-of-range UVs test clamping
    };

    const auto batch = renderer.build_batch({item});

    // 1. 3-layer quad counts & vertex/index buffer sizes (2 glyphs * 3 layers = 6 quads)
    VJ_CHECK(batch.shadow_quad_count == 2u);
    VJ_CHECK(batch.outline_quad_count == 2u);
    VJ_CHECK(batch.fill_quad_count == 2u);
    VJ_CHECK(batch.vertices.size() == 6u * 4u);
    VJ_CHECK(batch.indices.size() == 6u * 6u);

    // 2. Strict back-to-front 3-layer emit order: DropShadow -> InkOutline -> ForegroundFill
    for (size_t i = 0u; i < 8u; ++i) {
        VJ_CHECK(batch.vertices[i].layer == AtlasBatchLayer::DropShadow);
    }
    for (size_t i = 8u; i < 16u; ++i) {
        VJ_CHECK(batch.vertices[i].layer == AtlasBatchLayer::InkOutline);
    }
    for (size_t i = 16u; i < 24u; ++i) {
        VJ_CHECK(batch.vertices[i].layer == AtlasBatchLayer::ForegroundFill);
    }

    // 3. Shadow offset, outline expansion, and foreground position verification
    VJ_CHECK(std::fabs(batch.vertices[0u].pos_x - 34.0f) < 1e-4f);  // 32 + 2
    VJ_CHECK(std::fabs(batch.vertices[0u].pos_y - 403.0f) < 1e-4f); // 400 + 3
    VJ_CHECK(std::fabs(batch.vertices[8u].pos_x - 30.5f) < 1e-4f);  // 32 - 1.5
    VJ_CHECK(std::fabs(batch.vertices[16u].pos_x - 32.0f) < 1e-4f);
    VJ_CHECK(std::fabs(batch.vertices[20u].pos_x - 58.0f) < 1e-4f); // 32 + advance 26

    // 4. UV bounds strictly clamped to [0.0, 1.0]
    bool uv_ok = true;
    for (const auto& v : batch.vertices) {
        if (v.u < 0.0f || v.u > 1.0f || v.v < 0.0f || v.v > 1.0f) {
            uv_ok = false;
        }
    }
    VJ_CHECK(uv_ok);
    VJ_CHECK(std::fabs(batch.vertices[20u].u - 0.0f) < 1e-4f); // -0.2 clamped to 0.0
    VJ_CHECK(std::fabs(batch.vertices[21u].u - 1.0f) < 1e-4f); // 1.3 clamped to 1.0

    // 5. Index winding (0,1,2, 0,2,3) for quad 0 & quad 5
    VJ_CHECK(batch.indices[0u] == 0u && batch.indices[1u] == 1u && batch.indices[2u] == 2u);
    VJ_CHECK(batch.indices[3u] == 0u && batch.indices[4u] == 2u && batch.indices[5u] == 3u);
    VJ_CHECK(batch.indices[30u] == 20u && batch.indices[31u] == 21u && batch.indices[32u] == 22u);
    VJ_CHECK(batch.indices[33u] == 20u && batch.indices[34u] == 22u && batch.indices[35u] == 23u);

    // 6. Palette color unpacking (0xFFCC00FF)
    VJ_CHECK(std::fabs(batch.vertices[16u].color_r - 1.0f) < 1e-4f);
    VJ_CHECK(std::fabs(batch.vertices[16u].color_g - (204.0f / 255.0f)) < 1e-4f);
    VJ_CHECK(std::fabs(batch.vertices[16u].color_b - 0.0f) < 1e-4f);

    // 7. Fill-only mode (shadow & outline disabled)
    cfg.emit_drop_shadow = false;
    cfg.emit_ink_outline = false;
    renderer.set_config(cfg);
    const auto fill_only = renderer.build_batch({item});
    VJ_CHECK(fill_only.shadow_quad_count == 0u);
    VJ_CHECK(fill_only.outline_quad_count == 0u);
    VJ_CHECK(fill_only.fill_quad_count == 2u);
    VJ_CHECK(fill_only.vertices.size() == 8u);

    std::cout << "VjL10nAtlasBatchRenderer tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
