#include "vj_w7_comic_gpu_text_compositor.hpp"

#include <algorithm>
#include <cmath>

namespace vj::l10n {

VjW7ComicGpuTextCompositor::VjW7ComicGpuTextCompositor(const W7ComicComposeConfig& cfg) {
    configure(cfg);
}

void VjW7ComicGpuTextCompositor::configure(const W7ComicComposeConfig& cfg) {
    cfg_ = cfg;
    if (cfg_.atlas_width < 64u)  cfg_.atlas_width = 64u;
    if (cfg_.atlas_height < 64u) cfg_.atlas_height = 64u;
    if (cfg_.base_font_px < 8.0f) cfg_.base_font_px = 8.0f;
    if (cfg_.line_height_px < cfg_.base_font_px) cfg_.line_height_px = cfg_.base_font_px + 4.0f;
    reset_atlas();
}

void VjW7ComicGpuTextCompositor::reset_atlas() {
    atlas_rgba8_.assign(static_cast<size_t>(cfg_.atlas_width) * cfg_.atlas_height * 4u, 0u);
    glyph_cache_.clear();
    dirty_rects_.clear();
    shelf_x_     = 2u;
    shelf_y_     = 2u;
    shelf_row_h_ = 0u;
}

uint32_t VjW7ComicGpuTextCompositor::decode_utf8(std::string_view s, size_t& idx) noexcept {
    if (idx >= s.size()) return 0u;
    const uint8_t c0 = static_cast<uint8_t>(s[idx++]);
    if (c0 < 0x80u) return c0;
    if ((c0 & 0xE0u) == 0xC0u && idx < s.size()) {
        const uint8_t c1 = static_cast<uint8_t>(s[idx++]);
        return ((c0 & 0x1Fu) << 6u) | (c1 & 0x3Fu);
    }
    if ((c0 & 0xF0u) == 0xE0u && idx + 1u < s.size()) {
        const uint8_t c1 = static_cast<uint8_t>(s[idx++]);
        const uint8_t c2 = static_cast<uint8_t>(s[idx++]);
        return ((c0 & 0x0Fu) << 12u) | ((c1 & 0x3Fu) << 6u) | (c2 & 0x3Fu);
    }
    if ((c0 & 0xF8u) == 0xF0u && idx + 2u < s.size()) {
        const uint8_t c1 = static_cast<uint8_t>(s[idx++]);
        const uint8_t c2 = static_cast<uint8_t>(s[idx++]);
        const uint8_t c3 = static_cast<uint8_t>(s[idx++]);
        return ((c0 & 0x07u) << 18u) | ((c1 & 0x3Fu) << 12u) | ((c2 & 0x3Fu) << 6u) | (c3 & 0x3Fu);
    }
    return 0xFFFDu;
}

void VjW7ComicGpuTextCompositor::encode_utf8(uint32_t cp, std::string& dst) {
    if (cp < 0x80u) {
        dst.push_back(static_cast<char>(cp));
    } else if (cp < 0x800u) {
        dst.push_back(static_cast<char>(0xC0u | (cp >> 6u)));
        dst.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp < 0x10000u) {
        dst.push_back(static_cast<char>(0xE0u | (cp >> 12u)));
        dst.push_back(static_cast<char>(0x80u | ((cp >> 6u) & 0x3Fu)));
        dst.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else {
        dst.push_back(static_cast<char>(0xF0u | (cp >> 18u)));
        dst.push_back(static_cast<char>(0x80u | ((cp >> 12u) & 0x3Fu)));
        dst.push_back(static_cast<char>(0x80u | ((cp >> 6u) & 0x3Fu)));
        dst.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
}

std::vector<std::string> VjW7ComicGpuTextCompositor::split_pages(std::string_view utf8_script) {
    std::vector<std::string> pages;
    size_t start = 0u;
    size_t i = 0u;
    while (i < utf8_script.size()) {
        if (utf8_script.substr(i, 4u) == "<04>") {
            pages.emplace_back(utf8_script.substr(start, i - start));
            i += 4u;
            start = i;
        } else if (utf8_script.substr(i, 6u) == "[PAGE]") {
            pages.emplace_back(utf8_script.substr(start, i - start));
            i += 6u;
            start = i;
        } else {
            ++i;
        }
    }
    if (start <= utf8_script.size()) {
        std::string tail(utf8_script.substr(start));
        if (!tail.empty() || pages.empty()) {
            pages.push_back(std::move(tail));
        }
    }
    return pages;
}

W7ComicPaletteToken VjW7ComicGpuTextCompositor::palette_for_tag_index(int tag_idx, W7ComicPaletteToken base) noexcept {
    switch (tag_idx) {
    case 0: return base;
    case 1: return W7ComicPaletteToken::HeroRed;
    case 2: return W7ComicPaletteToken::VfxGold;
    case 3: return W7ComicPaletteToken::AlertYellow;
    case 4: return W7ComicPaletteToken::SystemCyan;
    default: return base;
    }
}

std::vector<W7ComicStyledGlyph> VjW7ComicGpuTextCompositor::parse_color_tags(
    std::string_view utf8_page,
    W7ComicPaletteToken default_palette
) {
    std::vector<W7ComicStyledGlyph> out;
    std::vector<W7ComicPaletteToken> color_stack;
    color_stack.push_back(default_palette);

    size_t i = 0u;
    while (i < utf8_page.size()) {
        if (utf8_page[i] == '<') {
            // Check <C0>..<C4>
            if (i + 3u < utf8_page.size() && (utf8_page[i + 1u] == 'C' || utf8_page[i + 1u] == 'c') &&
                utf8_page[i + 2u] >= '0' && utf8_page[i + 2u] <= '4' && utf8_page[i + 3u] == '>') {
                const int idx = utf8_page[i + 2u] - '0';
                if (idx == 0 && color_stack.size() > 1u) {
                    color_stack.pop_back();
                } else {
                    color_stack.push_back(palette_for_tag_index(idx, default_palette));
                }
                i += 4u;
                continue;
            }
            // Check </C>
            if (i + 3u < utf8_page.size() && utf8_page.substr(i, 4u) == "</C>") {
                if (color_stack.size() > 1u) {
                    color_stack.pop_back();
                }
                i += 4u;
                continue;
            }
            // Check <02:N>
            if (i + 5u < utf8_page.size() && utf8_page.substr(i, 4u) == "<02:" &&
                utf8_page[i + 4u] >= '0' && utf8_page[i + 4u] <= '4' && utf8_page[i + 5u] == '>') {
                const int idx = utf8_page[i + 4u] - '0';
                if (idx == 0 && color_stack.size() > 1u) {
                    color_stack.pop_back();
                } else {
                    color_stack.push_back(palette_for_tag_index(idx, default_palette));
                }
                i += 6u;
                continue;
            }
        }
        const uint32_t cp = decode_utf8(utf8_page, i);
        out.push_back(W7ComicStyledGlyph{cp, color_stack.back()});
    }
    return out;
}

bool VjW7ComicGpuTextCompositor::is_kinsoku_no_line_start(uint32_t cp) noexcept {
    switch (cp) {
    case 0x3002u: // 。
    case 0x3001u: // 、
    case 0xFF0Cu: // ，
    case 0xFF0Eu: // ．
    case 0xFF01u: // ！
    case 0xFF1Fu: // ？
    case 0x300Du: // 」
    case 0x300Fu: // 』
    case 0xFF09u: // ）
    case 0x3011u: // 】
    case 0x300Bu: // 》
    case 0x2026u: // …
    case 0x2014u: // —
    case ',': case '.': case '!': case '?': case ')': case ']':
        return true;
    default:
        return false;
    }
}

bool VjW7ComicGpuTextCompositor::is_kinsoku_no_line_end(uint32_t cp) noexcept {
    switch (cp) {
    case 0x300Cu: // 「
    case 0x300Eu: // 『
    case 0xFF08u: // （
    case 0x3010u: // 【
    case 0x300Au: // 《
    case '(': case '[':
        return true;
    default:
        return false;
    }
}

W7ComicSafeBox VjW7ComicGpuTextCompositor::compute_effective_safe_box(const W7ComicComposeConfig& cfg) noexcept {
    W7ComicSafeBox box = cfg.base_safe_box;
    box.left  = std::max(box.left,  32.0f + cfg.portrait_left_reserve_px);
    box.right = std::min(box.right, 608.0f - cfg.portrait_right_reserve_px);
    if (cfg.vfx_sprocket_active) {
        const float band = std::clamp(cfg.sprocket_band_px, 0.0f, 120.0f);
        box.top    = std::max(box.top,    band + 8.0f);
        box.bottom = std::min(box.bottom, 480.0f - band - 8.0f);
    }
    if (box.right < box.left + 32.0f) {
        box.right = box.left + 32.0f;
    }
    if (box.bottom < box.top + 24.0f) {
        box.bottom = box.top + 24.0f;
    }
    return box;
}

void VjW7ComicGpuTextCompositor::compute_ortho_horizontal(
    W7ComicAspectMode mode,
    float& out_left,
    float& out_right
) noexcept {
    float target_ar = 16.0f / 9.0f;
    if (mode == W7ComicAspectMode::Classic43) target_ar = 4.0f / 3.0f;
    else if (mode == W7ComicAspectMode::Ultrawide219) target_ar = 21.0f / 9.0f;
    const float expand = target_ar / (4.0f / 3.0f);
    const float margin = (640.0f * expand - 640.0f) * 0.5f;
    out_left  = -margin;
    out_right = 640.0f + margin;
}

void VjW7ComicGpuTextCompositor::set_active_script(std::string_view utf8_script, W7ComicOverlayScope scope) {
    active_scope_      = scope;
    script_pages_      = split_pages(utf8_script);
    active_page_index_ = 0u;
}

bool VjW7ComicGpuTextCompositor::advance_page() noexcept {
    if (active_page_index_ + 1u < script_pages_.size()) {
        ++active_page_index_;
        return true;
    }
    return false;
}

std::string_view VjW7ComicGpuTextCompositor::current_page_text() const noexcept {
    if (active_page_index_ < script_pages_.size()) {
        return script_pages_[active_page_index_];
    }
    return {};
}

W7ComicGlyphSlot VjW7ComicGpuTextCompositor::ensure_glyph_cached(uint32_t codepoint) {
    const auto it = glyph_cache_.find(codepoint);
    if (it != glyph_cache_.end()) {
        return it->second;
    }

    const bool is_wide = (codepoint >= 0x2E80u);
    const uint32_t gw = static_cast<uint32_t>(std::lround(is_wide ? cfg_.base_font_px : (cfg_.base_font_px * 0.55f)));
    const uint32_t gh = static_cast<uint32_t>(std::lround(cfg_.base_font_px));
    const uint32_t pad = 2u;

    if (shelf_x_ + gw + pad >= cfg_.atlas_width) {
        shelf_x_ = pad;
        shelf_y_ += shelf_row_h_ + pad;
        shelf_row_h_ = 0u;
    }
    if (shelf_y_ + gh + pad >= cfg_.atlas_height) {
        // Wrap cleanly if atlas fills
        shelf_x_ = pad;
        shelf_y_ = pad;
        shelf_row_h_ = 0u;
    }

    W7ComicGlyphSlot slot{};
    slot.codepoint = codepoint;
    slot.atlas_x   = shelf_x_;
    slot.atlas_y   = shelf_y_;
    slot.width_px  = std::max(4u, gw);
    slot.height_px = std::max(8u, gh);
    slot.advance_x = static_cast<float>(slot.width_px) + 1.0f;
    slot.u0        = static_cast<float>(slot.atlas_x) / static_cast<float>(cfg_.atlas_width);
    slot.v0        = static_cast<float>(slot.atlas_y) / static_cast<float>(cfg_.atlas_height);
    slot.u1        = static_cast<float>(slot.atlas_x + slot.width_px) / static_cast<float>(cfg_.atlas_width);
    slot.v1        = static_cast<float>(slot.atlas_y + slot.height_px) / static_cast<float>(cfg_.atlas_height);

    // Rasterize deterministic white alpha coverage pattern into RGBA8 atlas
    for (uint32_t y = 0u; y < slot.height_px; ++y) {
        for (uint32_t x = 0u; x < slot.width_px; ++x) {
            const size_t idx = (static_cast<size_t>(slot.atlas_y + y) * cfg_.atlas_width + (slot.atlas_x + x)) * 4u;
            const bool border = (x == 0u || y == 0u || x + 1u == slot.width_px || y + 1u == slot.height_px);
            const uint8_t alpha = (codepoint == ' ') ? 0u : (border ? 192u : 255u);
            atlas_rgba8_[idx + 0u] = 255u;
            atlas_rgba8_[idx + 1u] = 255u;
            atlas_rgba8_[idx + 2u] = 255u;
            atlas_rgba8_[idx + 3u] = alpha;
        }
    }

    shelf_x_ += slot.width_px + pad;
    shelf_row_h_ = std::max(shelf_row_h_, slot.height_px);
    glyph_cache_[codepoint] = slot;
    dirty_rects_.push_back(W7ComicAtlasDirtyRect{slot.atlas_x, slot.atlas_y, slot.width_px, slot.height_px, codepoint});
    return slot;
}

std::vector<W7ComicAtlasDirtyRect> VjW7ComicGpuTextCompositor::consume_dirty_rects() {
    std::vector<W7ComicAtlasDirtyRect> out;
    out.swap(dirty_rects_);
    return out;
}

void VjW7ComicGpuTextCompositor::emit_quad(
    W7ComicComposeResult& res,
    float x0, float y0, float x1, float y1,
    float u0, float v0, float u1, float v1,
    uint32_t rgba8,
    W7ComicQuadLayer layer,
    float ortho_left,
    float ortho_right
) const {
    const float inv_w = 2.0f / (ortho_right - ortho_left);
    const auto to_ndc_x = [ortho_left, inv_w](float x) noexcept { return (x - ortho_left) * inv_w - 1.0f; };
    const auto to_ndc_y = [](float y) noexcept { return 1.0f - (y / 480.0f) * 2.0f; };

    const uint32_t base = static_cast<uint32_t>(res.vertices.size());
    res.vertices.push_back(W7ComicGpuVertex{x0, y0, to_ndc_x(x0), to_ndc_y(y0), u0, v0, rgba8, layer});
    res.vertices.push_back(W7ComicGpuVertex{x1, y0, to_ndc_x(x1), to_ndc_y(y0), u1, v0, rgba8, layer});
    res.vertices.push_back(W7ComicGpuVertex{x1, y1, to_ndc_x(x1), to_ndc_y(y1), u1, v1, rgba8, layer});
    res.vertices.push_back(W7ComicGpuVertex{x0, y1, to_ndc_x(x0), to_ndc_y(y1), u0, v1, rgba8, layer});

    res.indices.push_back(base + 0u);
    res.indices.push_back(base + 1u);
    res.indices.push_back(base + 2u);
    res.indices.push_back(base + 0u);
    res.indices.push_back(base + 2u);
    res.indices.push_back(base + 3u);

    if (layer == W7ComicQuadLayer::DropShadow) ++res.shadow_quads;
    else if (layer == W7ComicQuadLayer::InkOutline) ++res.outline_quads;
    else ++res.fill_quads;
}

W7ComicComposeResult VjW7ComicGpuTextCompositor::compose_active_page(W7ComicPaletteToken default_palette) {
    W7ComicComposeResult res = compose_text(current_page_text(), active_scope_, default_palette);
    res.active_page_index = active_page_index_;
    res.total_pages       = script_pages_.size();
    return res;
}

W7ComicComposeResult VjW7ComicGpuTextCompositor::compose_text(
    std::string_view utf8_text,
    W7ComicOverlayScope scope,
    W7ComicPaletteToken default_palette
) {
    W7ComicComposeResult res{};
    res.effective_safe_box = compute_effective_safe_box(cfg_);
    compute_ortho_horizontal(cfg_.aspect_mode, res.ortho_left, res.ortho_right);
    res.total_pages = 1u;

    // DEC-022: Never overwrite stylized comic impact art / logos
    if (cfg_.skip_stylized_art && scope == W7ComicOverlayScope::StylizedArtSkip) {
        res.skipped_stylized_art = true;
        res.emitted = false;
        return res;
    }

    const auto styled = parse_color_tags(utf8_text, default_palette);
    if (styled.empty()) {
        return res;
    }

    // Wrap into lines honoring safe-box width & CJK kinsoku rules
    const float max_line_w = res.effective_safe_box.right - res.effective_safe_box.left;
    std::vector<std::vector<W7ComicStyledGlyph>> lines;
    std::vector<W7ComicStyledGlyph> cur_line;
    float cur_w = 0.0f;

    for (size_t i = 0u; i < styled.size(); ++i) {
        const auto& g = styled[i];
        if (g.codepoint == '\n') {
            lines.push_back(std::move(cur_line));
            cur_line.clear();
            cur_w = 0.0f;
            continue;
        }
        const auto slot = ensure_glyph_cached(g.codepoint);
        if (!cur_line.empty() && (cur_w + slot.advance_x) > max_line_w) {
            if (is_kinsoku_no_line_start(g.codepoint)) {
                // Keep closing punctuation attached to the current line (hanging punctuation)
                cur_line.push_back(g);
                ++res.kinsoku_adjustments;
                lines.push_back(std::move(cur_line));
                cur_line.clear();
                cur_w = 0.0f;
                continue;
            }
            if (is_kinsoku_no_line_end(cur_line.back().codepoint) && cur_line.size() > 1u) {
                // Push opening bracket to the next line
                const auto moved = cur_line.back();
                cur_line.pop_back();
                lines.push_back(std::move(cur_line));
                cur_line.clear();
                cur_line.push_back(moved);
                cur_line.push_back(g);
                cur_w = ensure_glyph_cached(moved.codepoint).advance_x + slot.advance_x;
                ++res.kinsoku_adjustments;
                continue;
            }
            lines.push_back(std::move(cur_line));
            cur_line.clear();
            cur_w = 0.0f;
        }
        cur_line.push_back(g);
        cur_w += slot.advance_x;
    }
    if (!cur_line.empty()) {
        lines.push_back(std::move(cur_line));
    }

    // Emit 3-layer quads in strict painter order: DropShadow -> InkOutline -> ForegroundFill
    struct Placed {
        float x0, y0, x1, y1, u0, v0, u1, v1;
        uint32_t fill_rgba;
    };
    std::vector<Placed> placed;

    float cursor_y = res.effective_safe_box.top;
    for (const auto& line : lines) {
        if (cursor_y + cfg_.base_font_px > res.effective_safe_box.bottom) {
            break;
        }
        std::string line_utf8;
        float cursor_x = res.effective_safe_box.left;
        for (const auto& g : line) {
            encode_utf8(g.codepoint, line_utf8);
            const auto slot = ensure_glyph_cached(g.codepoint);
            if (g.codepoint != ' ') {
                placed.push_back(Placed{
                    cursor_x,
                    cursor_y,
                    cursor_x + static_cast<float>(slot.width_px),
                    cursor_y + static_cast<float>(slot.height_px),
                    slot.u0, slot.v0, slot.u1, slot.v1,
                    static_cast<uint32_t>(g.palette)
                });
            }
            cursor_x += slot.advance_x;
        }
        res.wrapped_lines_utf8.push_back(std::move(line_utf8));
        cursor_y += cfg_.line_height_px;
    }

    res.line_count = res.wrapped_lines_utf8.size();
    const uint32_t shadow_rgba  = static_cast<uint32_t>(W7ComicPaletteToken::ShadowDark);
    const uint32_t outline_rgba = static_cast<uint32_t>(W7ComicPaletteToken::OutlineBlack);

    if (cfg_.emit_drop_shadow) {
        for (const auto& p : placed) {
            emit_quad(res,
                      p.x0 + cfg_.shadow_dx_px, p.y0 + cfg_.shadow_dy_px,
                      p.x1 + cfg_.shadow_dx_px, p.y1 + cfg_.shadow_dy_px,
                      p.u0, p.v0, p.u1, p.v1,
                      shadow_rgba, W7ComicQuadLayer::DropShadow, res.ortho_left, res.ortho_right);
        }
    }
    if (cfg_.emit_ink_outline) {
        const float e = cfg_.outline_expand_px;
        for (const auto& p : placed) {
            emit_quad(res,
                      p.x0 - e, p.y0 - e, p.x1 + e, p.y1 + e,
                      p.u0, p.v0, p.u1, p.v1,
                      outline_rgba, W7ComicQuadLayer::InkOutline, res.ortho_left, res.ortho_right);
        }
    }
    for (const auto& p : placed) {
        emit_quad(res,
                  p.x0, p.y0, p.x1, p.y1,
                  p.u0, p.v0, p.u1, p.v1,
                  p.fill_rgba, W7ComicQuadLayer::ForegroundFill, res.ortho_left, res.ortho_right);
    }

    res.emitted = (res.fill_quads > 0u);
    return res;
}

} // namespace vj::l10n
