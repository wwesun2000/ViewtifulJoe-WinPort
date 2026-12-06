#include "vj_overlay_tracker.hpp"

#include <algorithm>
#include <cctype>
#include <utility>

namespace vj::l10n {

namespace {

inline void fnv1a_feed_bytes(uint64_t& h, std::string_view s) noexcept {
    for (unsigned char c : s) {
        h ^= static_cast<uint64_t>(c);
        h *= 1099511628211ull;
    }
    h ^= 0xFFull;
    h *= 1099511628211ull;
}

inline void fnv1a_feed_u64(uint64_t& h, uint64_t v) noexcept {
    for (int i = 0; i < 8; ++i) {
        h ^= (v >> (i * 8)) & 0xFFull;
        h *= 1099511628211ull;
    }
}

inline bool boxes_overlap_x(const OverlaySafeBox& a, const OverlaySafeBox& b) noexcept {
    return (a.x < b.x + b.width) && (a.x + a.width > b.x);
}

inline bool boxes_collide_y(const OverlaySafeBox& a, const OverlaySafeBox& b, float min_gap) noexcept {
    return (a.y < b.y + b.height + min_gap) && (a.y + a.height + min_gap > b.y);
}

std::string normalize_ascii_upper(std::string_view raw) {
    std::string out;
    out.reserve(raw.size());
    bool prev_space = true;
    for (unsigned char c : raw) {
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            if (!prev_space) {
                out.push_back(' ');
                prev_space = true;
            }
        } else {
            out.push_back(static_cast<char>(std::toupper(c)));
            prev_space = false;
        }
    }
    while (!out.empty() && out.back() == ' ') {
        out.pop_back();
    }
    return out;
}

// DEC-022 canonical stylized title/mode art keys that must never be overlaid by HD CJK text
// across any aspect ratio or language when StylizedArtSkip is enabled.
bool is_dec022_stylized_art_key(std::string_view raw_key) {
    const std::string norm = normalize_ascii_upper(raw_key);
    static constexpr const char* kArtKeys[] = {
        "NEW GAME",
        "LOAD GAME",
        "OPTION",
        "OPTIONS",
        "VIEW MOVIE",
        "SWEET",
        "SWEET MODE",
        "KIDS",
        "ADULT",
        "V-RATED",
        "@-RATED",
        "ULTRA V-RATED",
        "HENSHIN-A-GO-GO, BABY!",
        "CAPCOM LOGO",
        "VIEWTIFUL JOE",
        "PRESS START",
    };
    for (const char* k : kArtKeys) {
        if (norm == k) {
            return true;
        }
    }
    return false;
}

} // namespace

uint64_t OverlayTextTracker::compute_dedup_key(
    std::string_view source_key,
    std::string_view display_text,
    size_t page_index,
    OverlayScope scope
) noexcept {
    uint64_t h = 14695981039346656037ull;
    fnv1a_feed_u64(h, static_cast<uint64_t>(scope));
    fnv1a_feed_u64(h, static_cast<uint64_t>(page_index));
    fnv1a_feed_bytes(h, source_key);
    fnv1a_feed_bytes(h, display_text);
    return h;
}

void OverlayTextTracker::set_skip_stylized_art(bool skip) noexcept {
    scope_enabled_[static_cast<size_t>(OverlayScope::StylizedArtSkip)] = !skip;
}

bool OverlayTextTracker::skip_stylized_art() const noexcept {
    return !scope_enabled_[static_cast<size_t>(OverlayScope::StylizedArtSkip)];
}

void OverlayTextTracker::set_scope_enabled(OverlayScope scope, bool enabled) noexcept {
    const size_t idx = static_cast<size_t>(scope);
    if (idx < scope_enabled_.size()) {
        scope_enabled_[idx] = enabled;
    }
}

bool OverlayTextTracker::is_scope_enabled(OverlayScope scope) const noexcept {
    const size_t idx = static_cast<size_t>(scope);
    return (idx < scope_enabled_.size()) ? scope_enabled_[idx] : false;
}

void OverlayTextTracker::register_sprite_key(
    uint64_t texture_hash,
    std::string dict_key,
    std::optional<OverlayScope> explicit_scope
) {
    hash_to_binding_[texture_hash] = SpriteBinding{std::move(dict_key), explicit_scope};
}

void OverlayTextTracker::clear_sprite_keys() {
    hash_to_binding_.clear();
}

void OverlayTextTracker::begin_frame(uint64_t frame_index, ngc::AspectRatioMode aspect_mode) {
    current_frame_ = frame_index;
    aspect_mode_   = aspect_mode;
    batches_.clear();
    emitted_dedup_keys_.clear();
}

OverlaySafeBox OverlayTextTracker::compute_aspect_safe_box(
    float base_x,
    float base_y,
    const DialogueLayout& layout,
    ngc::AspectRatioMode aspect_mode
) noexcept {
    constexpr float kBaseW   = 512.0f;
    constexpr float kBaseH   = 448.0f;
    constexpr float kBase43  = 4.0f / 3.0f;
    constexpr float kMarginX = 16.0f;
    constexpr float kMarginY = 16.0f;

    const float target_aspect = ngc::resolve_target_aspect_ratio(aspect_mode);
    const float canvas_w      = kBaseW * (target_aspect / kBase43);
    const float pillar_pad    = (std::max)(0.0f, (canvas_w - kBaseW) * 0.5f);

    const float safe_min_x = pillar_pad + kMarginX;
    const float safe_max_x = pillar_pad + kBaseW - kMarginX;
    const float safe_min_y = kMarginY;
    const float safe_max_y = kBaseH - kMarginY;

    const float clamped_w = (std::min)(layout.width, safe_max_x - safe_min_x);
    const float clamped_h = (std::min)(layout.height, safe_max_y - safe_min_y);

    const float mapped_x = pillar_pad + base_x;
    const float cx = std::clamp(mapped_x, safe_min_x, safe_max_x - clamped_w);
    const float cy = std::clamp(base_y,   safe_min_y, safe_max_y - clamped_h);

    OverlaySafeBox box{};
    box.x                = cx;
    box.y                = cy;
    box.width            = clamped_w;
    box.height           = clamped_h;
    box.scale_x          = layout.scale;
    box.scale_y          = layout.scale;
    box.logical_canvas_w = canvas_w;
    box.logical_canvas_h = kBaseH;
    return box;
}

void OverlayTextTracker::resolve_vertical_collisions(OverlaySafeBox& box) noexcept {
    constexpr float kSafeMinY = 16.0f;
    constexpr float kSafeMaxY = 448.0f - 16.0f;

    auto collides_any = [&](float candidate_y) noexcept -> bool {
        OverlaySafeBox probe = box;
        probe.y = candidate_y;
        for (const auto& existing : batches_) {
            if (boxes_overlap_x(probe, existing.box) &&
                boxes_collide_y(probe, existing.box, kOverlayMinVerticalGap)) {
                return true;
            }
        }
        return false;
    };

    if (!collides_any(box.y)) {
        return;
    }

    // Try stepping downward first, then stepping upward from the initial position to avoid oscillation.
    float down_y = box.y;
    for (size_t step = 0u; step <= batches_.size(); ++step) {
        bool hit = false;
        for (const auto& existing : batches_) {
            OverlaySafeBox probe = box;
            probe.y = down_y;
            if (boxes_overlap_x(probe, existing.box) &&
                boxes_collide_y(probe, existing.box, kOverlayMinVerticalGap)) {
                down_y = existing.box.y + existing.box.height + kOverlayMinVerticalGap;
                hit = true;
                break;
            }
        }
        if (!hit) {
            if (down_y + box.height <= kSafeMaxY) {
                box.y = down_y;
                ++vertical_collision_adjustments_;
                return;
            }
            break;
        }
    }

    float up_y = box.y;
    for (size_t step = 0u; step <= batches_.size(); ++step) {
        bool hit = false;
        for (const auto& existing : batches_) {
            OverlaySafeBox probe = box;
            probe.y = up_y;
            if (boxes_overlap_x(probe, existing.box) &&
                boxes_collide_y(probe, existing.box, kOverlayMinVerticalGap)) {
                up_y = existing.box.y - box.height - kOverlayMinVerticalGap;
                hit = true;
                break;
            }
        }
        if (!hit && up_y >= kSafeMinY) {
            box.y = up_y;
            ++vertical_collision_adjustments_;
            return;
        }
        if (up_y < kSafeMinY) {
            break;
        }
    }

    box.y = std::clamp(down_y, kSafeMinY, (std::max)(kSafeMinY, kSafeMaxY - box.height));
    ++vertical_collision_adjustments_;
}

void OverlayTextTracker::emit_batch(
    const std::string& key,
    const DictionaryEntry& entry,
    OverlayScope scope,
    float base_x,
    float base_y,
    size_t page_index
) {
    if (!is_scope_enabled(scope)) {
        if (scope == OverlayScope::StylizedArtSkip) {
            skipped_stylized_art_count_ += 1ull;
        }
        return;
    }

    const std::string& page_tag = entry.page_tag.empty() ? std::string("04") : entry.page_tag;
    const size_t total_pages = count_page_segments(entry.text, page_tag);
    const size_t clamped_page = (std::min)(page_index, total_pages - 1u);
    const std::string page_raw = extract_page_segment(entry.text, clamped_page, page_tag);
    const std::string display = strip_hex_control_tags(page_raw, page_tag);
    if (display.empty()) {
        return;
    }

    const uint64_t dkey = compute_dedup_key(key, display, clamped_page, scope);
    if (!emitted_dedup_keys_.insert(dkey).second) {
        ++deduplicated_batch_count_;
        return;
    }

    const DialogueLayout layout = layout_dialogue_box(base_x, base_y, display, overlay_cfg_);
    OverlayRenderBatch batch{};
    batch.source_key   = key;
    batch.display_text = display;
    batch.wrapped_text = layout.wrapped_text;
    batch.palette      = entry.palette;
    batch.scope        = scope;
    batch.fill_rgba    = static_cast<uint32_t>(entry.palette);
    batch.outline_rgba = static_cast<uint32_t>(ComicPaletteToken::OutlineBlack);
    batch.dedup_key    = dkey;
    batch.page_index   = clamped_page;
    batch.total_pages  = total_pages;
    batch.lines        = layout.lines;
    batch.box          = compute_aspect_safe_box(layout.x, layout.y, layout, aspect_mode_);
    resolve_vertical_collisions(batch.box);
    batches_.push_back(std::move(batch));
}

void OverlayTextTracker::observe_font_draw(
    const std::string& key_or_raw_text,
    float base_x,
    float base_y,
    size_t page_index,
    uint32_t msg_id,
    std::optional<OverlayScope> explicit_scope
) {
    OverlayScope resolved_scope = explicit_scope.has_value()
        ? *explicit_scope
        : (is_dec022_stylized_art_key(key_or_raw_text)
               ? OverlayScope::StylizedArtSkip
               : classify_default_overlay_scope(key_or_raw_text));

    if (!is_scope_enabled(resolved_scope)) {
        if (resolved_scope == OverlayScope::StylizedArtSkip) {
            skipped_stylized_art_count_ += 1ull;
        }
        return;
    }

    DictionaryEntry entry{};
    if (dict_ && msg_id != 0u && dict_->has_id(msg_id)) {
        entry = dict_->lookup_entry_by_id(msg_id);
    } else if (dict_) {
        entry = dict_->lookup_entry_text(key_or_raw_text);
    } else {
        entry.text = key_or_raw_text;
    }

    if (!explicit_scope.has_value() && entry.scope == OverlayScope::StylizedArtSkip) {
        resolved_scope = OverlayScope::StylizedArtSkip;
    }

    emit_batch(key_or_raw_text, entry, resolved_scope, base_x, base_y, page_index);
}

void OverlayTextTracker::observe_sprite_bind(
    uint64_t texture_hash,
    float base_x,
    float base_y,
    size_t page_index
) {
    const auto it = hash_to_binding_.find(texture_hash);
    if (it == hash_to_binding_.end()) {
        return;
    }
    const SpriteBinding& binding = it->second;
    OverlayScope resolved_scope = binding.explicit_scope.has_value()
        ? *binding.explicit_scope
        : (is_dec022_stylized_art_key(binding.dict_key)
               ? OverlayScope::StylizedArtSkip
               : classify_default_overlay_scope(binding.dict_key));

    if (!is_scope_enabled(resolved_scope)) {
        if (resolved_scope == OverlayScope::StylizedArtSkip) {
            skipped_stylized_art_count_ += 1ull;
        }
        return;
    }

    DictionaryEntry entry{};
    if (dict_) {
        entry = dict_->lookup_entry_text(binding.dict_key);
    } else {
        entry.text = binding.dict_key;
    }

    if (!binding.explicit_scope.has_value() && entry.scope == OverlayScope::StylizedArtSkip) {
        resolved_scope = OverlayScope::StylizedArtSkip;
    }

    emit_batch(binding.dict_key, entry, resolved_scope, base_x, base_y, page_index);
}

} // namespace vj::l10n
