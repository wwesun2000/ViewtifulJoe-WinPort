#include "vj_l10n_atlas_batch_renderer.hpp"

#include <algorithm>

namespace vj::l10n {

VjL10nAtlasBatchRenderer::VjL10nAtlasBatchRenderer(const AtlasBatchConfig& cfg) noexcept {
    set_config(cfg);
}

void VjL10nAtlasBatchRenderer::set_config(const AtlasBatchConfig& cfg) noexcept {
    cfg_                   = cfg;
    cfg_.viewport_w        = std::max<float>(1.0f, cfg.viewport_w);
    cfg_.viewport_h        = std::max<float>(1.0f, cfg.viewport_h);
    cfg_.outline_expand_px = std::max<float>(0.0f, cfg.outline_expand_px);
}

void VjL10nAtlasBatchRenderer::unpack_rgba_u32(
    uint32_t rgba,
    float& out_r,
    float& out_g,
    float& out_b,
    float& out_a
) noexcept {
    out_r = static_cast<float>((rgba >> 24u) & 0xFFu) / 255.0f;
    out_g = static_cast<float>((rgba >> 16u) & 0xFFu) / 255.0f;
    out_b = static_cast<float>((rgba >> 8u) & 0xFFu) / 255.0f;
    out_a = static_cast<float>(rgba & 0xFFu) / 255.0f;
}

void VjL10nAtlasBatchRenderer::emit_quad(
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
) const {
    const float cu0 = std::clamp<float>(u0, 0.0f, 1.0f);
    const float cv0 = std::clamp<float>(v0, 0.0f, 1.0f);
    const float cu1 = std::clamp<float>(u1, 0.0f, 1.0f);
    const float cv1 = std::clamp<float>(v1, 0.0f, 1.0f);

    float cr = 1.0f, cg = 1.0f, cb = 1.0f, ca = 1.0f;
    unpack_rgba_u32(rgba, cr, cg, cb, ca);

    auto make_vtx = [&](float px, float py, float tu, float tv) noexcept -> AtlasBatchVertex {
        AtlasBatchVertex v{};
        v.pos_x   = px;
        v.pos_y   = py;
        v.ndc_x   = (px / cfg_.viewport_w) * 2.0f - 1.0f;
        v.ndc_y   = 1.0f - (py / cfg_.viewport_h) * 2.0f;
        v.u       = tu;
        v.v       = tv;
        v.color_r = cr;
        v.color_g = cg;
        v.color_b = cb;
        v.color_a = ca;
        v.layer   = layer;
        return v;
    };

    const uint32_t base = static_cast<uint32_t>(dst.vertices.size());
    dst.vertices.push_back(make_vtx(x0, y0, cu0, cv0)); // 0: top-left
    dst.vertices.push_back(make_vtx(x1, y0, cu1, cv0)); // 1: top-right
    dst.vertices.push_back(make_vtx(x1, y1, cu1, cv1)); // 2: bottom-right
    dst.vertices.push_back(make_vtx(x0, y1, cu0, cv1)); // 3: bottom-left

    // Standard clockwise screen-space triangle winding: (0,1,2) and (0,2,3)
    dst.indices.push_back(base + 0u);
    dst.indices.push_back(base + 1u);
    dst.indices.push_back(base + 2u);
    dst.indices.push_back(base + 0u);
    dst.indices.push_back(base + 2u);
    dst.indices.push_back(base + 3u);
}

AtlasBatchDrawData VjL10nAtlasBatchRenderer::build_batch(
    const std::vector<AtlasBatchItemInput>& items
) const {
    AtlasBatchDrawData out{};

    size_t total_glyphs = 0u;
    for (const auto& it : items) {
        total_glyphs += it.glyphs.size();
    }
    const size_t layers_per_glyph =
        1u + (cfg_.emit_drop_shadow ? 1u : 0u) + (cfg_.emit_ink_outline ? 1u : 0u);
    out.vertices.reserve(total_glyphs * layers_per_glyph * 4u);
    out.indices.reserve(total_glyphs * layers_per_glyph * 6u);

    // Layer 1: DropShadow (backmost)
    if (cfg_.emit_drop_shadow) {
        for (const auto& item : items) {
            float pen_x = item.origin_x;
            for (const auto& g : item.glyphs) {
                emit_quad(
                    out,
                    pen_x + cfg_.shadow_offset_x,
                    item.origin_y + cfg_.shadow_offset_y,
                    pen_x + g.width + cfg_.shadow_offset_x,
                    item.origin_y + g.height + cfg_.shadow_offset_y,
                    g.u0, g.v0, g.u1, g.v1,
                    item.shadow_rgba,
                    AtlasBatchLayer::DropShadow
                );
                out.shadow_quad_count += 1u;
                pen_x += g.advance_x;
            }
        }
    }

    // Layer 2: Black Ink Outline (middle)
    if (cfg_.emit_ink_outline) {
        const float pad = cfg_.outline_expand_px;
        for (const auto& item : items) {
            float pen_x = item.origin_x;
            for (const auto& g : item.glyphs) {
                emit_quad(
                    out,
                    pen_x - pad,
                    item.origin_y - pad,
                    pen_x + g.width + pad,
                    item.origin_y + g.height + pad,
                    g.u0, g.v0, g.u1, g.v1,
                    item.outline_rgba,
                    AtlasBatchLayer::InkOutline
                );
                out.outline_quad_count += 1u;
                pen_x += g.advance_x;
            }
        }
    }

    // Layer 3: Foreground ComicPaletteToken Fill (frontmost)
    for (const auto& item : items) {
        float pen_x = item.origin_x;
        for (const auto& g : item.glyphs) {
            emit_quad(
                out,
                pen_x,
                item.origin_y,
                pen_x + g.width,
                item.origin_y + g.height,
                g.u0, g.v0, g.u1, g.v1,
                item.fill_rgba,
                AtlasBatchLayer::ForegroundFill
            );
            out.fill_quad_count += 1u;
            pen_x += g.advance_x;
        }
    }

    return out;
}

} // namespace vj::l10n
