#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Static Launcher Mod Order, HD Texture Pack &
// Comic Palette Swatch Preview Model (DEC-004 Strictly Zero-Motion)
// Standalone C++20, zero Win32 header dependency, zero timers, zero animations.
// Uses distinct ModPrev* identifiers to coexist cleanly with
// vj_launcher_subpanels_bridge.hpp, vj_launcher_layout.hpp, and vj_mod_loader.hpp.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vj::launcher {

enum class ModPrevLocale : uint8_t {
    ZhCn = 0u,
    EnUs = 1u,
    JaJp = 2u
};

struct ModPrevEntry {
    std::string id{};
    std::string display_name{};
    std::string version = "1.0.0";
    bool        enabled = true;
    int32_t     priority = 0; // higher = applied later / overrides earlier
};

struct ModPrevHdPackState {
    bool        hd_packs_enabled  = true;
    bool        prefetch_textures = false;
    std::string active_pack_name  = "default_hd_community";
    uint32_t    max_cache_mb      = 512u;
};

struct ModPrevPaletteSwatch {
    const char* name      = "";
    uint32_t    rgba8888  = 0u;
    const char* hex_label = "#000000FF";
};

class VjLauncherModPreviewModel {
public:
    static constexpr std::size_t kSwatchCount = 6u;

    VjLauncherModPreviewModel() = default;

    // Static mod list management & instant selection (DEC-004: zero animation)
    bool add_mod(ModPrevEntry entry);
    void clear_mods() noexcept;
    [[nodiscard]] std::size_t mod_count() const noexcept { return mods_.size(); }
    [[nodiscard]] const std::vector<ModPrevEntry>& mods() const noexcept { return mods_; }

    bool select_index(std::size_t idx) noexcept;
    [[nodiscard]] std::size_t selected_index() const noexcept { return selected_index_; }
    [[nodiscard]] const ModPrevEntry* selected_mod() const noexcept;

    // Deterministic move-up / move-down reordering; updates priority weights cleanly.
    bool move_selected_up() noexcept;
    bool move_selected_down() noexcept;

    // Mod enable/disable toggle
    bool set_mod_enabled(std::size_t idx, bool enabled) noexcept;
    bool toggle_selected_enabled() noexcept;
    [[nodiscard]] std::size_t enabled_mod_count() const noexcept;

    // HD texture pack toggle state
    void set_hd_packs_enabled(bool enabled) noexcept { hd_pack_.hd_packs_enabled = enabled; }
    void set_hd_pack_state(const ModPrevHdPackState& st);
    [[nodiscard]] const ModPrevHdPackState& hd_pack_state() const noexcept { return hd_pack_; }

    // Language switch preview (zh_CN / en_US / ja_JP)
    void set_preview_locale(ModPrevLocale loc) noexcept { preview_locale_ = loc; }
    [[nodiscard]] ModPrevLocale preview_locale() const noexcept { return preview_locale_; }
    [[nodiscard]] std::string preview_sample_headline() const;
    [[nodiscard]] std::string preview_hd_status_label() const;

    // Exact comic palette swatch RGBA export
    [[nodiscard]] static std::array<ModPrevPaletteSwatch, kSwatchCount> comic_palette_swatches() noexcept;

    // Deterministic JSON serialization of mod order, toggles, HD pack state, and swatches
    [[nodiscard]] std::string export_state_json() const;

private:
    void recompute_priorities() noexcept;
    static std::string escape_json(std::string_view raw);

    std::vector<ModPrevEntry> mods_{};
    std::size_t               selected_index_ = 0u;
    ModPrevHdPackState        hd_pack_{};
    ModPrevLocale             preview_locale_ = ModPrevLocale::ZhCn;
};

} // namespace vj::launcher
