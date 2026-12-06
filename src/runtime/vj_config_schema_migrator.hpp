#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Runtime Config Schema Migrator & Template Safety
// Enforcer (C++20)
// Parses and migrates RuntimeConfig JSON across schema revisions (v1/v2 -> v3),
// preserves user local iso_path, retains unknown-key telemetry, and strictly
// refuses emitting non-empty iso_path into any *.template.json file.
// Standalone C++20, zero external JSON dependencies, zero Win32 headers.
// ============================================================================

#include "../gfx/vj_config.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vj::runtime {

struct UnknownConfigKey {
    std::string key{};
    std::string raw_value{};
};

struct MigratedFieldRecord {
    std::string legacy_key{};
    std::string canonical_key{};
    std::string detail{};
};

struct ConfigMigrationReport {
    bool                             ok                      = false;
    uint32_t                         source_schema_version   = 0u;
    uint32_t                         target_schema_version   = 3u;
    bool                             migrated                = false;
    bool                             iso_path_preserved      = false;
    bool                             template_guard_blocked  = false;
    std::vector<MigratedFieldRecord> migrated_fields{};
    std::vector<UnknownConfigKey>    unknown_keys{};
    std::vector<std::string>         warnings{};
    std::string                      error{};
};

struct ConfigMigrationResult {
    vj::RuntimeConfig     config{};
    ConfigMigrationReport report{};
};

class VjConfigSchemaMigrator {
public:
    static constexpr uint32_t kCurrentSchemaVersion = 3u;

    // Returns true if path targets any *.template.json file (case-insensitive,
    // slash-normalized).
    [[nodiscard]] static bool is_template_config_path(std::string_view path) noexcept;

    // Validates whether emitting `config` to `target_path` satisfies the strict
    // template safety invariant: any *.template.json target MUST have an empty
    // iso_path (and by default refuses overwriting tracked templates unless
    // explicitly authorized with an empty iso_path).
    [[nodiscard]] static bool validate_template_safety(
        const vj::RuntimeConfig& config,
        std::string_view         target_path,
        bool                     allow_template_with_empty_iso,
        std::string*             out_reason = nullptr
    );

    // Detects schema revision (1, 2, or 3) from explicit "schema_version" or
    // legacy field signatures.
    [[nodiscard]] static uint32_t detect_schema_version(std::string_view json_text) noexcept;

    // Parses and migrates a RuntimeConfig JSON payload to kCurrentSchemaVersion.
    // Preserves user local iso_path (falling back to fallback_local_iso_path
    // only when JSON does not specify a non-empty iso_path) and records all
    // unrecognized top-level keys in report.unknown_keys.
    [[nodiscard]] static ConfigMigrationResult migrate_json_string(
        std::string_view json_text,
        std::string_view fallback_local_iso_path = {}
    );

    // Reads a JSON config file from disk and migrates it.
    [[nodiscard]] static ConfigMigrationResult load_and_migrate_file(
        const std::string& path,
        std::string_view   fallback_local_iso_path = {}
    );

    // Serializes a sanitized RuntimeConfig into deterministic UTF-8 JSON with
    // schema_version and optional retained unknown top-level keys.
    [[nodiscard]] static std::string serialize_config_json(
        const vj::RuntimeConfig&             config,
        uint32_t                             schema_version        = kCurrentSchemaVersion,
        const std::vector<UnknownConfigKey>& retained_unknown_keys = {}
    );

    // Writes a migrated RuntimeConfig to target_path. Strictly refuses to write
    // any non-empty iso_path into any *.template.json file (sets
    // template_guard_blocked=true and leaves disk untouched).
    [[nodiscard]] static bool save_migrated_file(
        const std::string&                   target_path,
        const vj::RuntimeConfig&             config,
        ConfigMigrationReport*               out_report                    = nullptr,
        const std::vector<UnknownConfigKey>& retained_unknown_keys         = {},
        bool                                 allow_template_with_empty_iso = false
    );

    // Loads and migrates source_path, then writes the migrated JSON to
    // target_path while enforcing template safety and optional unknown-key
    // retention.
    [[nodiscard]] static bool migrate_file(
        const std::string&     source_path,
        const std::string&     target_path,
        ConfigMigrationReport& out_report,
        bool                   retain_unknown_keys           = true,
        bool                   allow_template_with_empty_iso = false
    );
};

} // namespace vj::runtime
