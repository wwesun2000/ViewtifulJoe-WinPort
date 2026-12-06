#include "vj_prod_l10n_live_hud_router.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace vj::l10n {

void VjProdL10nLiveHudRouter::configure(const ProdL10nRouterConfig& cfg) noexcept {
    cfg_ = cfg;
    if (cfg_.max_scan_bytes == 0u) {
        cfg_.max_scan_bytes = 512u;
    }
    if (cfg_.base_font_px < 8.0f) {
        cfg_.base_font_px = 8.0f;
    }
    if (cfg_.min_vertical_gap < 0.0f) {
        cfg_.min_vertical_gap = 0.0f;
    }
}

void VjProdL10nLiveHudRouter::register_override(std::string key, ProdL10nTrilingualEntry entry) {
    if (key.empty()) {
        return;
    }
    overrides_[std::move(key)] = std::move(entry);
}

void VjProdL10nLiveHudRouter::clear_overrides() noexcept {
    overrides_.clear();
}

void VjProdL10nLiveHudRouter::begin_frame(uint64_t frame_index) {
    current_frame_ = frame_index;
    active_overlays_.clear();
    occupied_boxes_.clear();
    frame_dedup_hashes_.clear();
    ++stats_.frames_begun;
}

void VjProdL10nLiveHudRouter::reset() noexcept {
    active_overlays_.clear();
    occupied_boxes_.clear();
    frame_dedup_hashes_.clear();
    current_frame_ = 0ull;
    stats_         = ProdL10nRouterStats{};
}

std::string VjProdL10nLiveHudRouter::normalize_upper_collapsed(std::string_view text) {
    std::string up;
    up.reserve(text.size());
    bool prev_sp = false;
    for (const char ch : text) {
        const unsigned char c = static_cast<unsigned char>(ch);
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            if (!up.empty() && !prev_sp) {
                up.push_back(' ');
                prev_sp = true;
            }
        } else {
            up.push_back(static_cast<char>(std::toupper(c)));
            prev_sp = false;
        }
    }
    while (!up.empty() && up.back() == ' ') {
        up.pop_back();
    }
    return up;
}

bool VjProdL10nLiveHudRouter::is_stylized_art_skip_text(std::string_view plain_text) {
    const std::string up = normalize_upper_collapsed(plain_text);
    return up == "NEW GAME" || up == "LOAD GAME" || up == "OPTION" || up == "OPTIONS" ||
           up == "VIEW MOVIE" || up == "KIDS" || up == "ADULT" || up == "SWEET" ||
           up == "SWEET MODE" || up == "V-RATED" || up == "@-RATED" || up == "ULTRA V-RATED" ||
           up == "CAPCOM" || up == "CAPCOM LOGO" || up == "PRESS START" ||
           up == "TITLE_LOGO" || up == "VIEWTIFUL JOE";
}

void VjProdL10nLiveHudRouter::append_utf8_cp(std::string& out, uint32_t cp) {
    if (cp <= 0x7Fu) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FFu) {
        out.push_back(static_cast<char>(0xC0u | (cp >> 6u)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0xFFFFu) {
        out.push_back(static_cast<char>(0xE0u | (cp >> 12u)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6u) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else {
        out.push_back(static_cast<char>(0xF0u | (cp >> 18u)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 12u) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6u) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
}

std::string VjProdL10nLiveHudRouter::decode_shift_jis_to_utf8(std::span<const uint8_t> raw_bytes) {
    std::string out;
    out.reserve(raw_bytes.size() * 2u);

    size_t i = 0u;
    while (i < raw_bytes.size()) {
        const uint8_t b = raw_bytes[i];
        if (b == 0x00u) {
            break;
        }
        // Strip GameCube binary control bytes (e.g. 0x04 page break) except tab/LF
        if (b < 0x20u) {
            if (b == '\n' || b == '\t') {
                out.push_back(static_cast<char>(b));
            }
            ++i;
            continue;
        }
        // Standard printable ASCII
        if (b < 0x80u) {
            out.push_back(static_cast<char>(b));
            ++i;
            continue;
        }
        // Half-width katakana (Shift-JIS 0xA1..0xDF -> Unicode U+FF61..U+FF9F)
        if (b >= 0xA1u && b <= 0xDFu) {
            append_utf8_cp(out, 0xFF61u + static_cast<uint32_t>(b - 0xA1u));
            ++i;
            continue;
        }
        // 2-byte Shift-JIS lead byte (0x81..0x9F or 0xE0..0xEF)
        if (((b >= 0x81u && b <= 0x9Fu) || (b >= 0xE0u && b <= 0xEFu)) && (i + 1u < raw_bytes.size())) {
            const uint8_t b2 = raw_bytes[i + 1u];
            // Common Shift-JIS full-width space 0x81 0x40 -> ASCII space
            if (b == 0x81u && b2 == 0x40u) {
                out.push_back(' ');
            } else if (b == 0x82u && b2 >= 0x60u && b2 <= 0x79u) {
                // Full-width A-Z (0x82 0x60..0x79) -> ASCII A-Z
                out.push_back(static_cast<char>('A' + (b2 - 0x60u)));
            } else if (b == 0x82u && b2 >= 0x81u && b2 <= 0x9Au) {
                // Full-width a-z (0x82 0x81..0x9A) -> ASCII a-z
                out.push_back(static_cast<char>('a' + (b2 - 0x81u)));
            } else if (b == 0x82u && b2 >= 0x9Fu && b2 <= 0xF1u) {
                // Hiragana (0x82 0x9F..0xF1 -> U+3041..U+3093)
                append_utf8_cp(out, 0x3041u + static_cast<uint32_t>(b2 - 0x9Fu));
            } else if (b == 0x83u && b2 >= 0x40u && b2 <= 0x96u && b2 != 0x7Fu) {
                // Katakana (0x83 0x40..0x96, skipping 0x7F -> U+30A1..U+30F6)
                const uint32_t offset = (b2 < 0x7Fu) ? static_cast<uint32_t>(b2 - 0x40u)
                                                     : static_cast<uint32_t>(b2 - 0x41u);
                append_utf8_cp(out, 0x30A1u + offset);
            } else {
                // Preserve deterministic Shift-JIS hex token for unmapped kanji lookup keys
                static constexpr char kHex[] = "0123456789ABCDEF";
                out.push_back('[');
                out.push_back(kHex[(b >> 4u) & 0x0Fu]);
                out.push_back(kHex[b & 0x0Fu]);
                out.push_back(kHex[(b2 >> 4u) & 0x0Fu]);
                out.push_back(kHex[b2 & 0x0Fu]);
                out.push_back(']');
            }
            i += 2u;
            continue;
        }
        ++i;
    }
    return out;
}

uint64_t VjProdL10nLiveHudRouter::compute_dedup_hash(
    std::string_view key,
    std::string_view text,
    ProdL10nLocale locale,
    ProdL10nScope scope
) noexcept {
    uint64_t h = 14695981039346656037ull;
    auto mix = [&h](uint8_t b) {
        h ^= static_cast<uint64_t>(b);
        h *= 1099511628211ull;
    };
    for (const char c : key)  mix(static_cast<uint8_t>(c));
    mix(0x1Fu);
    for (const char c : text) mix(static_cast<uint8_t>(c));
    mix(0x1Eu);
    mix(static_cast<uint8_t>(locale));
    mix(static_cast<uint8_t>(scope));
    return h;
}

bool VjProdL10nLiveHudRouter::resolve_safe_box_collision(ProdL10nHudBox& box) const noexcept {
    bool adjusted = false;
    const float max_w = (std::max)(16.0f, cfg_.safe_box.right - cfg_.safe_box.left);
    const float max_h = (std::max)(16.0f, cfg_.safe_box.bottom - cfg_.safe_box.top);
    box.width  = (std::min)(box.width, max_w);
    box.height = (std::min)(box.height, max_h);

    box.x = (std::max)(cfg_.safe_box.left, (std::min)(box.x, cfg_.safe_box.right - box.width));
    box.y = (std::max)(cfg_.safe_box.top, (std::min)(box.y, cfg_.safe_box.bottom - box.height));

    auto overlaps = [](const ProdL10nHudBox& a, const ProdL10nHudBox& b) noexcept {
        return !(a.x + a.width <= b.x || b.x + b.width <= a.x ||
                 a.y + a.height <= b.y || b.y + b.height <= a.y);
    };

    for (size_t iter = 0u; iter < occupied_boxes_.size() + 4u; ++iter) {
        bool hit = false;
        for (const auto& other : occupied_boxes_) {
            if (overlaps(box, other)) {
                hit = true;
                adjusted = true;
                const float below_y = other.y + other.height + cfg_.min_vertical_gap;
                if (below_y + box.height <= cfg_.safe_box.bottom) {
                    box.y = below_y;
                } else {
                    const float above_y = other.y - box.height - cfg_.min_vertical_gap;
                    box.y = (std::max)(cfg_.safe_box.top, above_y);
                }
                break;
            }
        }
        if (!hit) {
            break;
        }
    }
    return adjusted;
}

std::vector<ProdL10nGpuQuad> VjProdL10nLiveHudRouter::build_three_layer_quads(
    const ProdL10nHudBox& box,
    uint32_t fill_rgba,
    uint32_t outline_rgba,
    uint32_t shadow_rgba
) {
    auto make_quad = [](uint8_t layer, float x, float y, float w, float h, uint32_t rgba) {
        ProdL10nGpuQuad q{};
        q.layer = layer;
        q.verts[0] = ProdL10nQuadVertex{x,     y,     0.0f, 0.0f, rgba};
        q.verts[1] = ProdL10nQuadVertex{x + w, y,     1.0f, 0.0f, rgba};
        q.verts[2] = ProdL10nQuadVertex{x + w, y + h, 1.0f, 1.0f, rgba};
        q.verts[3] = ProdL10nQuadVertex{x,     y + h, 0.0f, 1.0f, rgba};
        return q;
    };

    std::vector<ProdL10nGpuQuad> quads;
    quads.reserve(3u);
    // Layer 0: Drop shadow (+2, +2)
    quads.push_back(make_quad(0u, box.x + 2.0f, box.y + 2.0f, box.width, box.height, shadow_rgba));
    // Layer 1: Comic ink outline (-1, -1, +2w, +2h)
    quads.push_back(make_quad(1u, box.x - 1.0f, box.y - 1.0f, box.width + 2.0f, box.height + 2.0f, outline_rgba));
    // Layer 2: Foreground localized text fill
    quads.push_back(make_quad(2u, box.x, box.y, box.width, box.height, fill_rgba));
    return quads;
}

ProdL10nRouteResult VjProdL10nLiveHudRouter::scan_and_route_mem1(
    std::span<const uint8_t> mem1_bytes,
    uint32_t guest_vaddr,
    float anchor_x,
    float anchor_y
) {
    ++stats_.total_scans;
    ProdL10nRouteResult res{};
    res.guest_vaddr     = guest_vaddr;
    res.resolved_locale = cfg_.locale;

    if (guest_vaddr == 0u) {
        ++stats_.rejected_pointers;
        res.status = ProdL10nScanStatus::NullPointer;
        return res;
    }
    if (guest_vaddr < kMem1Base) {
        ++stats_.rejected_pointers;
        res.status = ProdL10nScanStatus::OutOfMem1Bounds;
        return res;
    }
    const size_t offset = static_cast<size_t>(guest_vaddr - kMem1Base);
    if (offset >= mem1_bytes.size() || offset >= kMem1Size) {
        ++stats_.rejected_pointers;
        res.status = ProdL10nScanStatus::OutOfMem1Bounds;
        return res;
    }

    const size_t avail = (std::min)(cfg_.max_scan_bytes, mem1_bytes.size() - offset);
    size_t raw_len = 0u;
    while (raw_len < avail && mem1_bytes[offset + raw_len] != 0x00u) {
        ++raw_len;
    }
    res.raw_byte_count = raw_len;
    if (raw_len == 0u) {
        res.status = ProdL10nScanStatus::EmptyString;
        return res;
    }

    res.decoded_source = decode_shift_jis_to_utf8(mem1_bytes.subspan(offset, raw_len));
    if (res.decoded_source.empty()) {
        res.status = ProdL10nScanStatus::EmptyString;
        return res;
    }

    // Lookup dictionary override (exact decoded source or normalized uppercase key)
    const ProdL10nTrilingualEntry* entry = nullptr;
    if (const auto it = overrides_.find(res.decoded_source); it != overrides_.end()) {
        entry = &it->second;
    } else if (const auto it2 = overrides_.find(normalize_upper_collapsed(res.decoded_source)); it2 != overrides_.end()) {
        entry = &it2->second;
    }

    ProdL10nScope resolved_scope = is_stylized_art_skip_text(res.decoded_source)
                                 ? ProdL10nScope::StylizedArtSkip
                                 : ProdL10nScope::FunctionalMenu;
    if (entry != nullptr) {
        resolved_scope = entry->scope;
        res.palette    = entry->palette;
    }
    res.scope = resolved_scope;

    // Enforce DEC-022 StylizedArtSkip
    if (cfg_.skip_stylized_art &&
        (resolved_scope == ProdL10nScope::StylizedArtSkip || is_stylized_art_skip_text(res.decoded_source))) {
        ++stats_.stylized_art_skipped;
        res.status               = ProdL10nScanStatus::SkippedStylizedArt;
        res.skipped_stylized_art = true;
        res.emitted              = false;
        return res;
    }

    // Select trilingual text with deterministic fallback chain
    if (entry != nullptr) {
        if (cfg_.locale == ProdL10nLocale::ZhCn && !entry->zh_cn.empty()) {
            res.display_text = entry->zh_cn;
        } else if (cfg_.locale == ProdL10nLocale::EnUs && !entry->en_us.empty()) {
            res.display_text = entry->en_us;
        } else if (cfg_.locale == ProdL10nLocale::JaJp && !entry->ja_jp.empty()) {
            res.display_text = entry->ja_jp;
        } else if (!entry->en_us.empty()) {
            res.display_text = entry->en_us;
        } else if (!entry->ja_jp.empty()) {
            res.display_text = entry->ja_jp;
        } else {
            res.display_text = res.decoded_source;
        }
    } else {
        res.display_text = res.decoded_source;
    }

    res.dedup_hash = compute_dedup_hash(res.decoded_source, res.display_text, cfg_.locale, res.scope);
    if (frame_dedup_hashes_.find(res.dedup_hash) != frame_dedup_hashes_.end()) {
        ++stats_.deduplicated_items;
        res.status  = ProdL10nScanStatus::Deduplicated;
        res.emitted = false;
        return res;
    }
    frame_dedup_hashes_.insert(res.dedup_hash);

    res.fill_rgba    = static_cast<uint32_t>(res.palette);
    res.outline_rgba = static_cast<uint32_t>(ProdL10nPalette::OutlineBlack);
    res.shadow_rgba  = static_cast<uint32_t>(ProdL10nPalette::ShadowDark);

    const float approx_w = (std::max)(48.0f, static_cast<float>(res.display_text.size()) * (cfg_.base_font_px * 0.55f));
    const float approx_h = cfg_.base_font_px + 8.0f;
    res.hud_box = ProdL10nHudBox{anchor_x, anchor_y, approx_w, approx_h};

    if (resolve_safe_box_collision(res.hud_box)) {
        res.collision_adjusted = true;
        ++stats_.collision_adjustments;
    }
    occupied_boxes_.push_back(res.hud_box);

    res.gpu_quads = build_three_layer_quads(res.hud_box, res.fill_rgba, res.outline_rgba, res.shadow_rgba);
    res.status    = ProdL10nScanStatus::Ok;
    res.emitted   = true;

    ++stats_.overlays_emitted;
    stats_.gpu_quads_emitted += res.gpu_quads.size();
    active_overlays_.push_back(res);
    return res;
}

} // namespace vj::l10n
