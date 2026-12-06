#include "vj_launcher_mod_preview_model.hpp"

#include <algorithm>
#include <utility>

namespace vj::launcher {

bool VjLauncherModPreviewModel::add_mod(ModPrevEntry entry) {
    if (entry.id.empty()) {
        return false;
    }
    for (const auto& existing : mods_) {
        if (existing.id == entry.id) {
            return false;
        }
    }
    mods_.push_back(std::move(entry));
    recompute_priorities();
    if (selected_index_ >= mods_.size()) {
        selected_index_ = 0u;
    }
    return true;
}

void VjLauncherModPreviewModel::clear_mods() noexcept {
    mods_.clear();
    selected_index_ = 0u;
}

bool VjLauncherModPreviewModel::select_index(std::size_t idx) noexcept {
    if (idx >= mods_.size()) {
        return false;
    }
    selected_index_ = idx;
    return true;
}

const ModPrevEntry* VjLauncherModPreviewModel::selected_mod() const noexcept {
    if (mods_.empty() || selected_index_ >= mods_.size()) {
        return nullptr;
    }
    return &mods_[selected_index_];
}

void VjLauncherModPreviewModel::recompute_priorities() noexcept {
    // Index 0 has highest priority (top of load order list)
    const auto n = static_cast<int32_t>(mods_.size());
    for (std::size_t i = 0u; i < mods_.size(); ++i) {
        mods_[i].priority = (n - static_cast<int32_t>(i)) * 10;
    }
}

bool VjLauncherModPreviewModel::move_selected_up() noexcept {
    if (mods_.size() < 2u || selected_index_ == 0u || selected_index_ >= mods_.size()) {
        return false;
    }
    std::swap(mods_[selected_index_], mods_[selected_index_ - 1u]);
    --selected_index_;
    recompute_priorities();
    return true;
}

bool VjLauncherModPreviewModel::move_selected_down() noexcept {
    if (mods_.size() < 2u || selected_index_ + 1u >= mods_.size()) {
        return false;
    }
    std::swap(mods_[selected_index_], mods_[selected_index_ + 1u]);
    ++selected_index_;
    recompute_priorities();
    return true;
}

bool VjLauncherModPreviewModel::set_mod_enabled(std::size_t idx, bool enabled) noexcept {
    if (idx >= mods_.size()) {
        return false;
    }
    mods_[idx].enabled = enabled;
    return true;
}

bool VjLauncherModPreviewModel::toggle_selected_enabled() noexcept {
    if (selected_index_ >= mods_.size()) {
        return false;
    }
    mods_[selected_index_].enabled = !mods_[selected_index_].enabled;
    return true;
}

std::size_t VjLauncherModPreviewModel::enabled_mod_count() const noexcept {
    std::size_t count = 0u;
    for (const auto& m : mods_) {
        if (m.enabled) {
            ++count;
        }
    }
    return count;
}

void VjLauncherModPreviewModel::set_hd_pack_state(const ModPrevHdPackState& st) {
    hd_pack_              = st;
    hd_pack_.max_cache_mb = std::clamp<uint32_t>(hd_pack_.max_cache_mb, 64u, 4096u);
}

std::string VjLauncherModPreviewModel::preview_sample_headline() const {
    switch (preview_locale_) {
    case ModPrevLocale::ZhCn:
        return "红侠乔：变身时刻！（静态预览）";
    case ModPrevLocale::JaJp:
        return "ビューティフル ジョー：変身！（静的プレビュー）";
    case ModPrevLocale::EnUs:
        return "Viewtiful Joe: Henshin-a-Go-Go! (Static Preview)";
    }
    return "";
}

std::string VjLauncherModPreviewModel::preview_hd_status_label() const {
    switch (preview_locale_) {
    case ModPrevLocale::ZhCn:
        return hd_pack_.hd_packs_enabled ? "高清纹理包：已启用" : "高清纹理包：已关闭";
    case ModPrevLocale::JaJp:
        return hd_pack_.hd_packs_enabled ? "HDテクスチャパック：有効" : "HDテクスチャパック：無効";
    case ModPrevLocale::EnUs:
        return hd_pack_.hd_packs_enabled ? "HD Texture Packs: Enabled" : "HD Texture Packs: Disabled";
    }
    return "";
}

std::array<ModPrevPaletteSwatch, VjLauncherModPreviewModel::kSwatchCount>
VjLauncherModPreviewModel::comic_palette_swatches() noexcept {
    return {{
        {"ComicInkBlack",   0x101014FFu, "#101014FF"},
        {"HeroCrimson",     0xE62117FFu, "#E62117FF"},
        {"VfxGold",         0xFFD21EFFu, "#FFD21EFF"},
        {"ComicPaperCream", 0xFFFDF8FFu, "#FFFDF8FF"},
        {"DeepCelNavy",     0x1B2036FFu, "#1B2036FF"},
        {"CelCyan",         0x38C6F4FFu, "#38C6F4FF"}
    }};
}

std::string VjLauncherModPreviewModel::escape_json(std::string_view raw) {
    std::string out;
    out.reserve(raw.size() + 8u);
    for (char c : raw) {
        switch (c) {
        case '"':  out.append("\\\""); break;
        case '\\': out.append("\\\\"); break;
        case '\n': out.append("\\n"); break;
        default:   out.push_back(c); break;
        }
    }
    return out;
}

std::string VjLauncherModPreviewModel::export_state_json() const {
    std::string out = "{\"preview_locale\":\"";
    switch (preview_locale_) {
    case ModPrevLocale::ZhCn: out.append("zh_CN"); break;
    case ModPrevLocale::EnUs: out.append("en_US"); break;
    case ModPrevLocale::JaJp: out.append("ja_JP"); break;
    }
    out.append("\",\"hd_packs_enabled\":");
    out.append(hd_pack_.hd_packs_enabled ? "true" : "false");
    out.append(",\"active_pack_name\":\"");
    out.append(escape_json(hd_pack_.active_pack_name));
    out.append("\",\"max_cache_mb\":");
    out.append(std::to_string(hd_pack_.max_cache_mb));
    out.append(",\"mods\":[");
    for (std::size_t i = 0u; i < mods_.size(); ++i) {
        if (i > 0u) {
            out.push_back(',');
        }
        out.append("{\"id\":\"");
        out.append(escape_json(mods_[i].id));
        out.append("\",\"enabled\":");
        out.append(mods_[i].enabled ? "true" : "false");
        out.append(",\"priority\":");
        out.append(std::to_string(mods_[i].priority));
        out.push_back('}');
    }
    out.append("],\"swatches\":[");
    const auto sw = comic_palette_swatches();
    for (std::size_t i = 0u; i < sw.size(); ++i) {
        if (i > 0u) {
            out.push_back(',');
        }
        out.append("{\"name\":\"");
        out.append(sw[i].name);
        out.append("\",\"hex\":\"");
        out.append(sw[i].hex_label);
        out.append("\"}");
    }
    out.append("]}");
    return out;
}

} // namespace vj::launcher
