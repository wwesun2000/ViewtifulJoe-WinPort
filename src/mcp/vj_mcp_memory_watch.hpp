#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace vj::mcp {

// Verified GVFJ08 Rev 0 MEM1 constants and global/struct offsets
// sourced from re_data/re_anchors_phase4_gameplay.json.
namespace mem_anchors {

inline constexpr uint32_t kMem1CachedBase   = (uint32_t{1u} << 31u);
inline constexpr uint32_t kMem1UncachedBase = (uint32_t{3u} << 30u);
inline constexpr uint32_t kMem1SizeBytes    = 24u * 1024u * 1024u; // 24 MiB (0x01800000)
inline constexpr uint32_t kMem1SafeLowFloor = 0x00003100u;         // Above Dolphin OS low vectors & BI2

// Verified global addresses (expressed as MEM1 base | verified offset)
inline constexpr uint32_t kGSysPtrAddr        = kMem1CachedBase | 0x00338F90u;
inline constexpr uint32_t kGSysFlagsAddr      = kMem1CachedBase | 0x00338F94u;
inline constexpr uint32_t kGTitleCtxPtrAddr   = kMem1CachedBase | 0x00339024u;
inline constexpr uint32_t kGTitleCtxBssAddr   = kMem1CachedBase | 0x0030C9A0u;
inline constexpr uint32_t kGTitleCtxSizeBytes = 664u;
inline constexpr uint32_t kPort0HeldAddr      = kMem1CachedBase | 0x0026F7B4u;

// Verified g_sys field offsets
inline constexpr uint32_t kGSysOffViewportX           = 0x00A4u;
inline constexpr uint32_t kGSysOffViewportY           = 0x00A8u;
inline constexpr uint32_t kGSysOffViewportW           = 0x00ACu;
inline constexpr uint32_t kGSysOffViewportH           = 0x00B0u;
inline constexpr uint32_t kGSysOffMainLoopFrameCount  = 0x00B4u;
inline constexpr uint32_t kGSysOffXfbFrontPtr         = 0x00C4u;
inline constexpr uint32_t kGSysOffXfbBackPtr          = 0x00C8u;
inline constexpr uint32_t kGSysOffXfbActiveDrawPtr    = 0x00CCu;
inline constexpr uint32_t kGSysOffLastViRetraceCount  = 0x00D0u;
inline constexpr uint32_t kGSysOffDifficultyUnlocks   = 0x00D4u;
inline constexpr uint32_t kGSysOffVfxActiveBitmask    = 0x0AB8u;
inline constexpr uint32_t kGSysOffDisplayFadeState    = 0x0CC4u;
inline constexpr uint32_t kGSysOffCameraFovyDeg       = 0x1B8Cu;
inline constexpr uint32_t kGSysMinRequiredSpan        = 0x1B90u;

// Verified g_title_ctx field offsets
inline constexpr uint32_t kTitleOffMajorState         = 0x0000u;
inline constexpr uint32_t kTitleOffSubState           = 0x0001u;
inline constexpr uint32_t kTitleOffProgScanState      = 0x0002u;
inline constexpr uint32_t kTitleOffProgScanCursor     = 0x0003u;
inline constexpr uint32_t kTitleOffDifficultyReady    = 0x0006u;
inline constexpr uint32_t kTitleOffProgScanTimer      = 0x000Cu;
inline constexpr uint32_t kTitleOffTransitionParam    = 0x0014u;
inline constexpr uint32_t kTitleOffIntroFrameCounter  = 0x0030u;
inline constexpr uint32_t kTitleOffAsyncDatReqHandle  = 0x0038u;
inline constexpr uint32_t kTitleOffTitleMenuPhase     = 0x003Cu;
inline constexpr uint32_t kTitleOffLogoRootObj        = 0x0040u;
inline constexpr uint32_t kTitleOffLogoLayerObj1      = 0x0044u;
inline constexpr uint32_t kTitleOffTitleMenuPanelObj  = 0x0078u;
inline constexpr uint32_t kTitleOffDifficultyHdrObj   = 0x01A8u;

} // namespace mem_anchors

// Caller-provided MEM1 read/write callbacks (big-endian guest memory space).
using MemReadCallback = std::function<bool(
    uint32_t vaddr,
    uint32_t length,
    std::vector<uint8_t>& out_bytes,
    std::string& out_err
)>;

using MemWriteCallback = std::function<bool(
    uint32_t vaddr,
    const uint8_t* data,
    uint32_t length,
    std::string& out_err
)>;

enum class WatchAccessKind : uint8_t {
    Read      = 1u,
    Write     = 2u,
    ReadWrite = 3u
};

enum class FreezeWidth : uint8_t {
    U8  = 1u,
    U16 = 2u,
    U32 = 4u
};

struct WatchpointEntry {
    uint32_t        id                  = 0u;
    uint32_t        vaddr               = 0u;
    uint32_t        size_bytes          = 4u;
    WatchAccessKind access              = WatchAccessKind::Write;
    bool            enabled             = true;
    bool            only_on_value_change = false;
    std::optional<uint32_t> match_value;
    uint64_t        hit_count           = 0ull;
    std::string     label;
};

struct WatchHitEvent {
    uint32_t        watchpoint_id = 0u;
    uint32_t        access_vaddr  = 0u;
    uint32_t        access_size   = 0u;
    WatchAccessKind access_kind   = WatchAccessKind::Write;
    uint32_t        pc            = 0u;
    uint32_t        frame_index   = 0u;
    uint32_t        old_value     = 0u;
    uint32_t        new_value     = 0u;
    std::string     label;
};

struct FreezeEntry {
    uint32_t    id            = 0u;
    uint32_t    vaddr         = 0u;
    FreezeWidth width         = FreezeWidth::U32;
    uint32_t    value         = 0u;
    bool        enabled       = true;
    uint64_t    apply_count   = 0ull;
    std::string label;
};

struct FreezeApplyReport {
    uint32_t applied_count = 0u;
    uint32_t skipped_count = 0u;
    uint32_t failed_count  = 0u;
    std::vector<std::string> errors;
};

struct ByteDiffRun {
    uint32_t             vaddr  = 0u;
    uint32_t             offset = 0u;
    std::vector<uint8_t> before_bytes;
    std::vector<uint8_t> after_bytes;
};

struct WordDiffEntry {
    uint32_t vaddr        = 0u;
    uint32_t offset       = 0u;
    uint32_t before_u32   = 0u;
    uint32_t after_u32    = 0u;
    uint32_t xor_mask     = 0u;
    int64_t  signed_delta = 0ll;
};

struct RangeDiffResult {
    uint32_t                   base_vaddr          = 0u;
    uint32_t                   bytes_compared      = 0u;
    uint32_t                   changed_byte_count  = 0u;
    uint32_t                   changed_word_count  = 0u;
    std::vector<ByteDiffRun>   byte_runs;
    std::vector<WordDiffEntry> word_diffs;
};

struct MemorySnapshot {
    std::string          name;
    uint32_t             base_vaddr  = 0u;
    uint32_t             frame_index = 0u;
    std::vector<uint8_t> bytes;
};

struct DecodedGSys {
    uint32_t base_vaddr                 = 0u;
    uint32_t g_sys_flags                = 0u;
    bool     has_g_sys_flags            = false;
    bool     soft_reset_requested       = false;
    bool     fast_title_skip_flag       = false;

    uint32_t viewport_x                 = 0u;
    uint32_t viewport_y                 = 0u;
    uint32_t viewport_w                 = 0u;
    uint32_t viewport_h                 = 0u;
    uint32_t main_loop_frame_counter    = 0u; // +0x00B4
    uint32_t xfb_front_ptr              = 0u; // +0x00C4
    uint32_t xfb_back_ptr               = 0u; // +0x00C8
    uint32_t xfb_active_draw_ptr        = 0u; // +0x00CC
    uint32_t last_vi_retrace_count      = 0u; // +0x00D0
    uint32_t difficulty_unlock_flags    = 0u; // +0x00D4
    bool     v_rated_unlocked           = false;
    bool     ultra_v_rated_unlocked     = false;
    uint32_t vfx_active_bitmask         = 0u; // +0x0AB8
    uint8_t  display_fade_or_clear      = 0u; // +0x0CC4
    float    camera_fovy_deg            = 0.0f; // +0x1B8C
    bool     camera_fovy_finite         = false;
};

struct DecodedGTitleCtx {
    uint32_t                base_vaddr                 = 0u;
    int8_t                  major_state                = 0;  // +0x0000
    int8_t                  sub_state                  = 0;  // +0x0001
    uint8_t                 prog_scan_state            = 0u; // +0x0002
    uint8_t                 prog_scan_cursor           = 0u; // +0x0003
    uint8_t                 difficulty_cursor_or_ready = 0u; // +0x0006
    uint32_t                prog_scan_timer_frames     = 0u; // +0x000C
    float                   title_transition_param     = 0.0f; // +0x0014
    bool                    transition_param_finite    = false;
    uint32_t                intro_frame_counter        = 0u; // +0x0030
    uint32_t                async_dat_req_handle       = 0u; // +0x0038
    int8_t                  title_menu_phase           = 0;  // +0x003C
    uint32_t                logo_root_obj              = 0u; // +0x0040
    std::array<uint32_t, 5> logo_layer_objs{};               // +0x0044..+0x0054
    uint32_t                title_menu_panel_obj       = 0u; // +0x0078
    uint32_t                difficulty_header_obj      = 0u; // +0x01A8
    std::string             stage_label;
};

class VjMcpMemoryWatch {
public:
    static constexpr size_t   kMaxWatchpoints    = 128u;
    static constexpr size_t   kMaxFreezeEntries  = 64u;
    static constexpr size_t   kMaxHitHistory     = 512u;
    static constexpr uint32_t kMaxWatchRangeSize = 4096u;
    static constexpr uint32_t kMaxSnapshotBytes  = 65536u;

    VjMcpMemoryWatch() = default;

    // --- MEM1 address validation & big-endian helpers ---
    static bool is_valid_mem1_range(uint32_t vaddr, uint32_t length) noexcept;
    static bool is_safe_freeze_range(uint32_t vaddr, uint32_t length) noexcept;
    static bool try_mem1_offset(uint32_t vaddr, uint32_t& out_offset) noexcept;

    static uint16_t decode_be_u16(const uint8_t* ptr) noexcept;
    static uint32_t decode_be_u32(const uint8_t* ptr) noexcept;
    static float    decode_be_f32(const uint8_t* ptr) noexcept;
    static void     encode_be_value(FreezeWidth width, uint32_t value, uint8_t* out_buf) noexcept;

    // --- Read/Write watchpoints ---
    uint32_t add_watchpoint(
        uint32_t vaddr,
        uint32_t size_bytes,
        WatchAccessKind access,
        const std::string& label,
        std::string& out_err,
        bool only_on_value_change = false,
        std::optional<uint32_t> match_value = std::nullopt
    );
    bool remove_watchpoint(uint32_t id);
    bool set_watchpoint_enabled(uint32_t id, bool enabled);
    void clear_watchpoints();
    const std::vector<WatchpointEntry>& watchpoints() const noexcept { return watchpoints_; }

    // Invoked by runtime memory bus hooks on guest reads/writes.
    // Returns number of watchpoints triggered by this access.
    uint32_t notify_memory_access(
        uint32_t access_vaddr,
        uint32_t access_size,
        WatchAccessKind access_kind,
        uint32_t old_value,
        uint32_t new_value,
        uint32_t pc,
        uint32_t frame_index
    );

    const std::vector<WatchHitEvent>& hit_history() const noexcept { return hit_history_; }
    void clear_hit_history() noexcept { hit_history_.clear(); }

    // --- Value-freeze engine (strictly capped at safe MEM1) ---
    uint32_t add_freeze(
        uint32_t vaddr,
        FreezeWidth width,
        uint32_t value,
        const std::string& label,
        std::string& out_err
    );
    bool remove_freeze(uint32_t id);
    bool set_freeze_enabled(uint32_t id, bool enabled);
    bool update_freeze_value(uint32_t id, uint32_t new_value);
    void clear_freezes();
    const std::vector<FreezeEntry>& freezes() const noexcept { return freezes_; }

    // Master safety gate for freeze writes (enabled by default; can be paused globally).
    void set_freeze_master_enabled(bool enabled) noexcept { freeze_master_enabled_ = enabled; }
    bool freeze_master_enabled() const noexcept { return freeze_master_enabled_; }

    FreezeApplyReport apply_freezes(const MemWriteCallback& writer);

    // --- Delta snapshots & diff_be_ranges ---
    static bool diff_be_ranges(
        uint32_t base_vaddr,
        const std::vector<uint8_t>& before,
        const std::vector<uint8_t>& after,
        RangeDiffResult& out_diff,
        std::string& out_err
    );

    bool capture_snapshot(
        const std::string& name,
        uint32_t base_vaddr,
        uint32_t length,
        uint32_t frame_index,
        const MemReadCallback& reader,
        std::string& out_err
    );
    bool remove_snapshot(const std::string& name);
    const MemorySnapshot* find_snapshot(const std::string& name) const noexcept;

    bool diff_snapshots(
        const std::string& before_name,
        const std::string& after_name,
        RangeDiffResult& out_diff,
        std::string& out_err
    ) const;

    bool diff_snapshot_against_live(
        const std::string& before_name,
        const MemReadCallback& reader,
        RangeDiffResult& out_diff,
        std::string& out_err
    ) const;

    // --- Live GVFJ08 g_sys & g_title_ctx decoders ---
    static bool decode_g_sys_at(
        uint32_t g_sys_base_vaddr,
        const MemReadCallback& reader,
        DecodedGSys& out_sys,
        std::string& out_err
    );

    static bool decode_g_sys_from_globals(
        const MemReadCallback& reader,
        DecodedGSys& out_sys,
        std::string& out_err
    );

    static bool decode_g_title_ctx_at(
        uint32_t title_ctx_base_vaddr,
        const MemReadCallback& reader,
        DecodedGTitleCtx& out_ctx,
        std::string& out_err
    );

    static bool decode_g_title_ctx_from_globals(
        const MemReadCallback& reader,
        DecodedGTitleCtx& out_ctx,
        std::string& out_err
    );

    static std::string title_major_state_label(int8_t major_state);

    // --- Crisp JSON serializers for MCP responses ---
    static std::string format_gsys_json(const DecodedGSys& sys);
    static std::string format_title_ctx_json(const DecodedGTitleCtx& ctx);
    static std::string format_diff_json(const RangeDiffResult& diff, size_t max_entries = 64u);
    static std::string format_hit_history_json(const std::vector<WatchHitEvent>& hits, size_t max_entries = 64u);

private:
    static bool access_matches(WatchAccessKind watch_kind, WatchAccessKind event_kind) noexcept;
    static bool ranges_overlap(uint32_t a_off, uint32_t a_len, uint32_t b_off, uint32_t b_len) noexcept;
    static bool read_be_u32_cb(const MemReadCallback& reader, uint32_t vaddr, uint32_t& out_val, std::string& out_err);
    static bool read_be_f32_cb(const MemReadCallback& reader, uint32_t vaddr, float& out_val, std::string& out_err);
    static bool read_be_u8_cb(const MemReadCallback& reader, uint32_t vaddr, uint8_t& out_val, std::string& out_err);
    static std::string json_escape(const std::string& s);
    static std::string hex_u32(uint32_t val);

    uint32_t                     next_watchpoint_id_    = 1u;
    uint32_t                     next_freeze_id_        = 1u;
    bool                         freeze_master_enabled_ = true;
    std::vector<WatchpointEntry> watchpoints_;
    std::vector<WatchHitEvent>   hit_history_;
    std::vector<FreezeEntry>     freezes_;
    std::vector<MemorySnapshot>  snapshots_;
};

} // namespace vj::mcp
