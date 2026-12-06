#pragma once

// ============================================================================
// Viewtiful Joe WinPort — L10n Comic Font Atlas -> GPU Quad Vertex/Index
// Batch Emitter (3-Layer: DropShadow -> Black Ink Outline -> Foreground Fill)
// Standalone C++20, zero <d3d11.h> / <vulkan/vulkan.h> / <windows.h> dependency.
// Uses distinct AtlasBatch* identifiers to coexist cleanly with
// vj_live_overlay_coordinator.hpp and vj_comic_font_atlas.hpp.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <vector>

namespace vj::l10n {

enum class AtlasBatchLayer : uint8_t {
    DropShadow     = 0u,
    InkOutline     = 1u,
    ForegroundFill = 2u
};

struct AtlasBatchGlyphInput {
    uint32_t codepoint = 0u;
    float    u0        = 0.0f;
    float    v0        = 0.0f;
    float    u1        = 1.0f;
    float    v1        = 1.0f;
    float    width     = 16.0f;
    float    height    = 24.0f;
    float    advance_x = 16.0f;
};

struct AtlasBatchItemInput {
    float                            origin_x     = 0.0f;
    float                            origin_y     = 0.0f;
    uint32_t                         fill_rgba    = 0xFFFFFFFFu; // RRGGBBAA
    uint32_t                         outline_rgba = 0x101014FFu; // #101014 comic ink
    uint32_t                         shadow_rgba  = 0x000000B0u;
    std::vector<AtlasBatchGlyphInput> glyphs;
};

struct AtlasBatchConfig {
    float viewport_w         = 640.0f;
    float viewport_h         = 480.0f;
    float shadow_offset_x    = 2.0f;
    float shadow_offset_y    = 2.0f;
    float outline_expand_px  = 1.5f;
    bool  emit_drop_shadow   = true;
    bool  emit_ink_outline   = true;
};

struct AtlasBatchVertex {
    float           pos_x   = 0.0f; // Screen-space X
    float           pos_y   = 0.0f; // Screen-space Y
    float           ndc_x   = 0.0f; // [-1 .. +1]
    float           ndc_y   = 0.0f; // [-1 .. +1]
    float           u       = 0.0f; // [0 .. 1]
    float           v       = 0.0f; // [0 .. 1]
    float           color_r = 1.0f;
    float           color_g = 1.0f;
    float           color_b = 1.0f;
    float           color_a = 1.0f;
    AtlasBatchLayer layer   = AtlasBatchLayer::ForegroundFill;
};

struct AtlasBatchDrawData {
    std::vector<AtlasBatchVertex> vertices;
    std::vector<uint32_t>         indices; // 6 indices per quad: (0,1,2, 0,2,3)
    uint32_t                      shadow_quad_count  = 0u;
    uint32_t                      outline_quad_count = 0u;
    uint32_t                      fill_quad_count    = 0u;
};

class VjL10nAtlasBatchRenderer {
public:
    explicit VjL10nAtlasBatchRenderer(const AtlasBatchConfig& cfg = AtlasBatchConfig{}) noexcept;

    void set_config(const AtlasBatchConfig& cfg) noexcept;
    [[nodiscard]] const AtlasBatchConfig& config() const noexcept { return cfg_; }

    // Emits GPU-ready 2D screen-space quad vertex/index arrays strictly in 3-layer order:
    // DropShadow -> InkOutline -> ForegroundFill.
    [[nodiscard]] AtlasBatchDrawData build_batch(
        const std::vector<AtlasBatchItemInput>& items
    ) const;

    // Unpacks RRGGBBAA uint32 into normalized [0..1] RGBA floats.
    static void unpack_rgba_u32(
        uint32_t rgba,
        float& out_r,
        float& out_g,
        float& out_b,
        float& out_a
    ) noexcept;

private:
    void emit_quad(
        AtlasBatchDrawData& dst,
        float x0,
        float y0,
        float x1,
        float y1,
        float u0,
        float v0,
        float u1,
        float v1,
        uint32_t rgba,
        AtlasBatchLayer layer
    ) const;

    AtlasBatchConfig cfg_{};
};

} // namespace vj::l10n
