#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Wave 7 Static Zero-Motion Win32 Launcher Shell &
// Real-ISO Probe Compositor (DEC-004 Strictly Static Compliant)
// Pure C++20 (/std:c++20 /W4 /utf-8 clean), zero Win32 headers, strictly
// opaque instant static comic panel layout.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vj::launcher {

inline constexpr uint32_t kW7GcDiscMagic = 0xC2339F3Du; // Big-endian magic at ISO offset 0x1C

enum class W7LauncherBackend : uint8_t {
    Vulkan13   = 0u,
    Direct3D11 = 1u
};

enum class W7LauncherAspect : uint8_t {
    Ratio4x3  = 0u,
    Ratio16x9 = 1u,
    Ratio21x9 = 2u
};

enum class W7LauncherAA : uint8_t {
    None = 0u,
    Msaa = 1u,
    Fxaa = 2u
};

enum class W7LauncherLocale : uint8_t {
    ZhCn = 0u,
    EnUs = 1u,
    JaJp = 2u
};

enum class W7StaticPaintOp : uint8_t {
    FillSolidRect   = 0u,
    DrawInkBorder   = 1u,
    DrawStaticLabel = 2u,
    DrawRegionBadge = 3u
};

struct W7StaticPaintCommand {
    W7StaticPaintOp op         = W7StaticPaintOp::FillSolidRect;
    int32_t         x          = 0;
    int32_t         y          = 0;
    int32_t         w          = 0;
    int32_t         h          = 0;
    uint32_t        rgba8      = 0x0F172AFFu; // Strictly opaque (0xFF alpha)
    uint32_t        border_px  = 2u;
    std::string     text{};
};

struct W7LauncherSettings {
    std::string       iso_path{}; // Strictly empty "" in clean templates
    W7LauncherBackend backend                = W7LauncherBackend::Vulkan13;
    W7LauncherAspect  aspect                 = W7LauncherAspect::Ratio16x9;
    uint32_t          internal_scale         = 2u; // Clamped to [1..6]
    W7LauncherAA      anti_aliasing          = W7LauncherAA::Fxaa;
    uint32_t          fps_cap                = 60u;
    bool              comic_subtitle_overlay = true;
    W7LauncherLocale  ui_locale              = W7LauncherLocale::ZhCn;
};

struct W7IsoProbeResult {
    bool        valid               = false;
    std::string game_id{};
    std::string region              = "UNKNOWN";
    std::string disc_title{};
    bool        sweet_mode_unlocked = false;
    std::string recommended_locale  = "zh_CN";
    std::string diagnostic{};
};

struct W7LauncherStaticAudit {
    bool zero_motion_only   = true;
    bool opaque_panels_only = true;
    bool pure_cpp_header    = true;
    bool clean_template_iso = true;
};

class VjW7Win32LauncherShell {
public:
    static constexpr uint32_t kMinInternalScale = 1u;
    static constexpr uint32_t kMaxInternalScale = 6u;
    static constexpr uint32_t kMinFpsCap        = 30u;
    static constexpr uint32_t kMaxFpsCap        = 240u;

    VjW7Win32LauncherShell() = default;
    ~VjW7Win32LauncherShell() = default;

    void reset_to_clean_defaults() noexcept;
    void set_settings(const W7LauncherSettings& s);
    [[nodiscard]] const W7LauncherSettings& settings() const noexcept { return settings_; }

    // Mutators with bounds clamping
    void set_backend(W7LauncherBackend backend) noexcept { settings_.backend = backend; }
    void set_aspect(W7LauncherAspect aspect) noexcept { settings_.aspect = aspect; }
    void set_internal_scale(uint32_t scale) noexcept;
    void set_anti_aliasing(W7LauncherAA aa) noexcept { settings_.anti_aliasing = aa; }
    void set_fps_cap(uint32_t fps) noexcept;
    void set_comic_subtitle_overlay(bool enabled) noexcept { settings_.comic_subtitle_overlay = enabled; }
    void set_ui_locale(W7LauncherLocale loc) noexcept { settings_.ui_locale = loc; }

    // Real-file & in-memory GameCube ISO header probing (GVFJ08 / GVFE08 / GVFP08)
    [[nodiscard]] W7IsoProbeResult probe_iso_header_bytes(std::span<const uint8_t> header_bytes);
    [[nodiscard]] W7IsoProbeResult probe_iso_file(const std::filesystem::path& iso_file_path);
    [[nodiscard]] const W7IsoProbeResult& last_probe() const noexcept { return last_probe_; }

    // Settings JSON serialization / deserialization (clean template guard enforces iso_path == "")
    [[nodiscard]] std::string serialize_settings_json(bool as_clean_template = false) const;
    bool parse_settings_json(std::string_view json_text, std::string& out_error);
    bool save_settings_json(const std::filesystem::path& path, bool as_clean_template, std::string& out_error) const;
    bool load_settings_json(const std::filesystem::path& path, std::string& out_error);

    // Generates crisp instant static comic panel paint commands (zero motion, strictly opaque)
    [[nodiscard]] std::vector<W7StaticPaintCommand> build_static_paint_commands(
        uint32_t canvas_w,
        uint32_t canvas_h
    ) const;

    [[nodiscard]] W7LauncherStaticAudit audit_static_compliance() const noexcept;

    [[nodiscard]] static std::string_view backend_name(W7LauncherBackend b) noexcept;
    [[nodiscard]] static std::string_view aspect_name(W7LauncherAspect a) noexcept;
    [[nodiscard]] static std::string_view aa_name(W7LauncherAA aa) noexcept;
    [[nodiscard]] static std::string_view locale_code(W7LauncherLocale loc) noexcept;

private:
    static std::string json_escape(std::string_view raw);
    static bool extract_json_string(std::string_view json, std::string_view key, std::string& out_val);
    static bool extract_json_u32(std::string_view json, std::string_view key, uint32_t& out_val);
    static bool extract_json_bool(std::string_view json, std::string_view key, bool& out_val);

    W7LauncherSettings settings_{};
    W7IsoProbeResult   last_probe_{};
};

} // namespace vj::launcher
