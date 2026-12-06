#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Trilingual Dictionary Hot-Reloader, Fallback Chain
// (zh_CN -> en_US -> ja_JP -> raw), Patch Overlay Stack & Missing-Key Logger
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct HotReload* identifiers to coexist cleanly with vj_l10n.hpp
// and vj_l10n_pipeline.hpp.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace vj::l10n {

enum class HotReloadLocale : uint8_t {
    ZhCn = 0u,
    EnUs = 1u,
    JaJp = 2u
};

enum class HotReloadSourceTier : uint8_t {
    RawFallback = 0u,
    BaseLocale  = 1u,
    FanPatch    = 2u
};

struct HotReloadLookupResult {
    std::string         key{};
    std::string         text{};
    HotReloadLocale     resolved_locale = HotReloadLocale::ZhCn;
    HotReloadSourceTier source_tier     = HotReloadSourceTier::RawFallback;
    bool                found           = false;
    bool                used_fallback   = false;
    std::string         source_label{};
};

struct HotReloadLayerInfo {
    std::string                      label{};
    std::filesystem::path            file_path{};
    HotReloadLocale                  locale   = HotReloadLocale::ZhCn;
    int32_t                          priority = 0; // higher overrides lower
    bool                             is_patch = false;
    int64_t                          last_mtime_ns = 0;
    uint64_t                         last_size     = 0ull;
    uint64_t                         content_hash  = 0ull;
    uint32_t                         reload_count  = 0u;
    std::unordered_map<std::string, std::string> entries{};
};

struct HotReloadMissingKeyRecord {
    std::string key{};
    std::string raw_fallback{};
    uint64_t    hit_count = 0ull;
};

class VjLocaleHotReloader {
public:
    VjLocaleHotReloader();

    [[nodiscard]] static std::string_view locale_code(HotReloadLocale loc) noexcept;
    [[nodiscard]] static std::vector<HotReloadLocale> build_fallback_chain(HotReloadLocale primary);

    void set_primary_locale(HotReloadLocale primary);
    [[nodiscard]] HotReloadLocale primary_locale() const noexcept { return primary_locale_; }
    [[nodiscard]] const std::vector<HotReloadLocale>& fallback_chain() const noexcept { return fallback_chain_; }

    // Registers a base locale JSON file (priority = 0) or fan-patch overlay JSON file (priority > 0).
    // Supports flat {"KEY": "text"} or {"entries": {"KEY": "text"}} or trilingual {"KEY": {"zh_CN": ..., "en_US": ..., "ja_JP": ...}}.
    bool register_base_file(HotReloadLocale locale, const std::filesystem::path& path);
    bool register_patch_file(std::string label,
                             HotReloadLocale locale,
                             const std::filesystem::path& path,
                             int32_t priority = 100);

    // Polls disk mtime / size / content hash and reloads any modified files. Returns number of layers reloaded.
    uint32_t poll_and_reload_changed();

    // Resolves a key through primary -> fallback chain (highest priority patch first per locale) -> raw fallback.
    [[nodiscard]] HotReloadLookupResult resolve(std::string_view key, std::string_view raw_fallback = "");

    // Missing-key discovery tracking (deduplicated by key).
    [[nodiscard]] std::size_t missing_key_count() const noexcept { return missing_keys_.size(); }
    [[nodiscard]] std::vector<HotReloadMissingKeyRecord> missing_keys_snapshot() const;
    [[nodiscard]] std::string export_missing_keys_json() const;
    bool write_missing_keys_json(const std::filesystem::path& out_path) const;
    void clear_missing_keys() noexcept;

    [[nodiscard]] std::size_t layer_count() const noexcept { return layers_.size(); }
    [[nodiscard]] uint64_t total_reload_events() const noexcept { return total_reloads_; }

private:
    static bool load_layer_from_disk(HotReloadLayerInfo& layer, bool force_read);
    static bool parse_simple_json_map(std::string_view content,
                                      HotReloadLocale target_locale,
                                      std::unordered_map<std::string, std::string>& out_entries);
    static uint64_t fnv1a_64(std::string_view data) noexcept;
    static std::string escape_json_string(std::string_view s);
    void sort_layers_by_priority();

    HotReloadLocale                            primary_locale_ = HotReloadLocale::ZhCn;
    std::vector<HotReloadLocale>               fallback_chain_{};
    std::vector<HotReloadLayerInfo>            layers_{};
    std::unordered_map<std::string, HotReloadMissingKeyRecord> missing_keys_{};
    uint64_t                                   total_reloads_ = 0ull;
};

} // namespace vj::l10n
