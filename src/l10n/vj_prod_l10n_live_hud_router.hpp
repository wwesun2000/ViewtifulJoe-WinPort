#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace vj::l10n {

enum class ProdL10nLocale : uint8_t {
    ZhCn = 0u,
    EnUs = 1u,
    JaJp = 2u
};

enum class ProdL10nScope : uint8_t {
    StoryDialogue   = 0u,
    FunctionalMenu  = 1u,
    SystemPrompt    = 2u,
    StylizedArtSkip = 3u
};

enum class ProdL10nPalette : uint32_t {
    DialogueWhite = 0xFFFDF8FFu,
    HeroRed       = 0xE62117FFu,
    VfxGold       = 0xFFD21EFFu,
    AlertYellow   = 0xFFE94AFFu,
    SystemCyan    = 0x4CE8FFFFu,
    OutlineBlack  = 0x101014FFu,
    ShadowDark    = 0x000000D9u
};

enum class ProdL10nScanStatus : uint8_t {
    Ok                 = 0u,
    NullPointer        = 1u,
    OutOfMem1Bounds    = 2u,
    EmptyString        = 3u,
    SkippedStylizedArt = 4u,
    Deduplicated       = 5u
};

struct ProdL10nSafeBox {
    float left   = 32.0f;
    float top    = 16.0f;
    float right  = 608.0f;
    float bottom = 464.0f;
};

struct ProdL10nTrilingualEntry {
    std::string     zh_cn;
    std::string     en_us;
    std::string     ja_jp;
    ProdL10nPalette palette = ProdL10nPalette::DialogueWhite;
    ProdL10nScope   scope   = ProdL10nScope::FunctionalMenu;
};

struct ProdL10nQuadVertex {
    float    x     = 0.0f;
    float    y     = 0.0f;
    float    u     = 0.0f;
    float    v     = 0.0f;
    uint32_t rgba8 = 0xFFFFFFFFu;
};

struct ProdL10nGpuQuad {
    uint8_t                          layer = 0u; // 0=shadow, 1=outline, 2=fill
    std::array<ProdL10nQuadVertex, 4> verts{};
    std::array<uint32_t, 6>          indices{0u, 1u, 2u, 0u, 2u, 3u};
};

struct ProdL10nHudBox {
    float x      = 0.0f;
    float y      = 0.0f;
    float width  = 0.0f;
    float height = 0.0f;
};

struct ProdL10nRouterConfig {
    ProdL10nLocale  locale                = ProdL10nLocale::ZhCn;
    bool            skip_stylized_art     = true; // DEC-022
    size_t          max_scan_bytes        = 512u;
    float           base_font_px          = 24.0f;
    float           min_vertical_gap      = 4.0f;
    ProdL10nSafeBox safe_box{};
};

struct ProdL10nRouteResult {
    ProdL10nScanStatus           status               = ProdL10nScanStatus::EmptyString;
    bool                         emitted              = false;
    bool                         skipped_stylized_art = false;
    bool                         collision_adjusted   = false;
    uint32_t                     guest_vaddr          = 0u;
    size_t                       raw_byte_count       = 0u;
    ProdL10nLocale               resolved_locale      = ProdL10nLocale::ZhCn;
    ProdL10nScope                scope                = ProdL10nScope::FunctionalMenu;
    ProdL10nPalette              palette              = ProdL10nPalette::DialogueWhite;
    uint32_t                     fill_rgba            = static_cast<uint32_t>(ProdL10nPalette::DialogueWhite);
    uint32_t                     outline_rgba         = static_cast<uint32_t>(ProdL10nPalette::OutlineBlack);
    uint32_t                     shadow_rgba          = static_cast<uint32_t>(ProdL10nPalette::ShadowDark);
    std::string                  decoded_source;
    std::string                  display_text;
    ProdL10nHudBox               hud_box{};
    std::vector<ProdL10nGpuQuad> gpu_quads{};
    uint64_t                     dedup_hash           = 0ull;
};

struct ProdL10nRouterStats {
    uint64_t frames_begun          = 0ull;
    uint64_t total_scans           = 0ull;
    uint64_t rejected_pointers     = 0ull;
    uint64_t stylized_art_skipped  = 0ull;
    uint64_t deduplicated_items    = 0ull;
    uint64_t collision_adjustments = 0ull;
    uint64_t overlays_emitted      = 0ull;
    uint64_t gpu_quads_emitted     = 0ull;
};

class VjProdL10nLiveHudRouter {
public:
    static constexpr uint32_t kMem1Base = 0x80000000u;
    static constexpr uint32_t kMem1Size = 0x01800000u; // 24 MiB

    VjProdL10nLiveHudRouter() noexcept = default;
    ~VjProdL10nLiveHudRouter() = default;

    void configure(const ProdL10nRouterConfig& cfg) noexcept;
    void set_locale(ProdL10nLocale locale) noexcept { cfg_.locale = locale; }
    void set_skip_stylized_art(bool skip) noexcept { cfg_.skip_stylized_art = skip; }
    void set_safe_box(const ProdL10nSafeBox& box) noexcept { cfg_.safe_box = box; }

    void register_override(std::string key, ProdL10nTrilingualEntry entry);
    void clear_overrides() noexcept;

    void begin_frame(uint64_t frame_index);
    void reset() noexcept;

    // Scans a null-terminated Shift-JIS/ASCII buffer from guest MEM1 and routes to comic HD HUD quads.
    [[nodiscard]] ProdL10nRouteResult scan_and_route_mem1(
        std::span<const uint8_t> mem1_bytes,
        uint32_t guest_vaddr,
        float anchor_x,
        float anchor_y
    );

    // DEC-022 StylizedArtSkip classifier (PRESS START, NEW GAME, SWEET MODE, CAPCOM, etc.)
    [[nodiscard]] static bool is_stylized_art_skip_text(std::string_view plain_text);
    [[nodiscard]] static std::string decode_shift_jis_to_utf8(std::span<const uint8_t> raw_bytes);
    [[nodiscard]] static uint64_t compute_dedup_hash(
        std::string_view key,
        std::string_view text,
        ProdL10nLocale locale,
        ProdL10nScope scope
    ) noexcept;

    [[nodiscard]] const ProdL10nRouterConfig& config() const noexcept { return cfg_; }
    [[nodiscard]] const std::vector<ProdL10nRouteResult>& active_overlays() const noexcept { return active_overlays_; }
    [[nodiscard]] const ProdL10nRouterStats& stats() const noexcept { return stats_; }
    [[nodiscard]] uint64_t current_frame() const noexcept { return current_frame_; }

private:
    static std::string normalize_upper_collapsed(std::string_view text);
    static void append_utf8_cp(std::string& out, uint32_t cp);
    bool resolve_safe_box_collision(ProdL10nHudBox& box) const noexcept;
    static std::vector<ProdL10nGpuQuad> build_three_layer_quads(
        const ProdL10nHudBox& box,
        uint32_t fill_rgba,
        uint32_t outline_rgba,
        uint32_t shadow_rgba
    );

    ProdL10nRouterConfig                                     cfg_{};
    std::unordered_map<std::string, ProdL10nTrilingualEntry> overrides_{};
    std::vector<ProdL10nRouteResult>                         active_overlays_{};
    std::vector<ProdL10nHudBox>                              occupied_boxes_{};
    std::unordered_set<uint64_t>                             frame_dedup_hashes_{};
    uint64_t                                                 current_frame_ = 0ull;
    ProdL10nRouterStats                                      stats_{};
};

} // namespace vj::l10n
