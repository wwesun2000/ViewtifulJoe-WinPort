#pragma once

#include <cstddef>
#include <cstdint>
#include <istream>
#include <ostream>
#include <string>
#include <vector>

namespace vj::mcp {

struct IsoInfo {
    bool        loaded         = false;
    std::string path;
    std::string game_id;
    std::string title;
    uint8_t     revision       = 0;
    uint32_t    dol_offset     = 0;
    uint32_t    entry_point    = 0;
    uint32_t    fst_file_count = 0;
};

struct RegSnapshot {
    uint32_t pc          = 0;
    uint32_t lr          = 0;
    uint32_t ctr         = 0;
    uint32_t xer         = 0;
    uint32_t msr         = 0;
    uint32_t cr          = 0;
    uint32_t r[32]{};
    uint64_t tb_ticks    = 0;
    uint64_t insn_count  = 0;
    uint32_t frame_count = 0;
};

struct FramebufferInfo {
    uint32_t    width       = 640;
    uint32_t    height      = 480;
    std::string format      = "RGBA8";
    uint32_t    frame_count = 0;
    uint64_t    hash_fnv1a  = 0;
    bool        has_pixels  = false;
};

struct GxDiagInfo {
    uint64_t fifo_bytes         = 0;
    uint64_t fifo_writes        = 0;
    uint32_t frame_count        = 0;
    uint32_t aspect_mode        = 0;
    float    target_aspect      = 4.0f / 3.0f;
    float    ortho_left         = 0.0f;
    float    ortho_right        = 640.0f;
    float    ortho_top          = 0.0f;
    float    ortho_bottom       = 480.0f;
    uint32_t overlay_text_count = 0;
    std::string gpu_adapter;
    bool gpu_hardware_accelerated = false;
    uint32_t gpu_msaa_samples = 0u;
    uint64_t gpu_cached_states = 0u;
    uint64_t gpu_texture_hits = 0u;
    uint64_t gpu_texture_misses = 0u;
    uint64_t gpu_texture_cache_bytes = 0u;
    uint64_t gpu_descriptor_pools = 0u;
    uint64_t gpu_descriptor_watermark_hits = 0u;
    uint64_t gpu_draw_batches = 0u;
    uint64_t gpu_triangles = 0u;
    std::string gpu_backend;
    std::string dxgi_present_status = "unobserved";
    uint64_t completed_output_frames = 0;
    uint32_t vi_retraces = 0;
    bool live_game_frame = false;
    bool windowed = false;
};

struct L10nTextureCandidate {
    uint64_t content_hash = 0u;
    uint32_t width = 0u;
    uint32_t height = 0u;
    uint32_t gx_format = 0u;
    uint32_t seen_count = 0u;
};

struct L10nDiagInfo {
    bool        overlay_enabled    = true;
    std::string active_locale      = "zh_CN";
    uint32_t    overlay_text_count = 0;
    uint32_t    dictionary_entries = 0;
    uint32_t    frame_count        = 0;
    std::vector<L10nTextureCandidate> unmapped_candidates;
    uint32_t translated_font_texels = 0;
};

struct AudioDiagInfo {
    uint32_t    sample_rate_hz = 32000;
    uint32_t    active_voices  = 0;
    uint64_t    mixed_frames   = 0;
    bool        muted          = false;
    float       master_volume  = 1.0f;
    uint64_t    nonzero_samples = 0;
    uint64_t    clipped_samples = 0;
    uint64_t    soft_limited_samples = 0;
    uint64_t    non_finite_samples = 0;
    float       peak_abs = 0.0f;
    bool        soft_limiter_active = false;
};

struct OsThreadDiagEntry {
    uint32_t    thread_va  = 0;
    int32_t     priority   = 16;
    std::string state      = "READY";
    uint32_t    pc         = 0;
    uint32_t    stack_ptr  = 0;
};

struct RuntimeDiagInfo {
    uint32_t                       pc                        = 0;
    uint32_t                       frame_count               = 0;
    uint64_t                       insn_count                = 0;
    uint32_t                       active_thread_count       = 0;
    std::vector<OsThreadDiagEntry> threads;
    uint32_t                       arena_lo                  = 0;
    uint32_t                       arena_hi                  = 0;
    uint32_t                       free_arena_bytes          = 0;
    uint32_t                       pending_dvd_callbacks     = 0;
    uint64_t                       submitted_gx_draw_batches = 0;
    uint32_t                       vfx_mode_flags            = 0;
    bool                           vfx_slow_active           = false;
    bool                           vfx_mach_speed_active     = false;
    bool                           vfx_zoom_active           = false;
};

struct PadInjectState {
    uint32_t port      = 0;
    uint16_t buttons   = 0;
    int8_t   stick_x   = 0;
    int8_t   stick_y   = 0;
    int8_t   cstick_x  = 0;
    int8_t   cstick_y  = 0;
    uint8_t  trigger_l = 0;
    uint8_t  trigger_r = 0;
};

class IMcpDebugTarget {
public:
    virtual ~IMcpDebugTarget() = default;

    virtual bool mcp_boot(const std::string& iso_path, std::string& out_msg) = 0;
    virtual bool mcp_reset(std::string& out_msg) = 0;
    virtual uint32_t mcp_step_frames(uint32_t count, uint32_t max_insns_per_frame, std::string& out_summary) = 0;
    virtual bool mcp_inject_pad(const PadInjectState& pad, std::string& out_msg) = 0;
    virtual FramebufferInfo mcp_framebuffer_info() const = 0;
    virtual bool mcp_save_screenshot_bmp(const std::string& out_path, FramebufferInfo& out_info, std::string& out_err) const = 0;
    virtual bool mcp_read_be_u32(uint32_t vaddr, uint32_t& out_val, std::string& out_err) const = 0;
    virtual bool mcp_write_be_u32(uint32_t vaddr, uint32_t val, std::string& out_err) = 0;
    virtual RegSnapshot mcp_read_regs() const = 0;
    virtual GxDiagInfo mcp_gx_diag() const = 0;
    virtual IsoInfo mcp_iso_info() const = 0;
    virtual std::vector<std::string> mcp_list_fst(const std::string& filter, size_t limit) const = 0;

    // Optional read-only diagnostics with backwards-compatible default implementations
    // so existing IMcpDebugTarget subclasses compile without modification.
    virtual bool mcp_read_be_range(
        uint32_t vaddr,
        uint32_t length,
        std::vector<uint8_t>& out_bytes,
        std::string& out_err
    ) const;

    virtual L10nDiagInfo mcp_l10n_diag() const;
    virtual AudioDiagInfo mcp_audio_diag() const;
    virtual RuntimeDiagInfo mcp_runtime_diag() const;
};

class McpStdioServer {
public:
    static constexpr uint32_t kMaxReadRangeBytes = 256u;

    explicit McpStdioServer(IMcpDebugTarget& target);

    // Processes a single JSON-RPC 2.0 request string; returns empty string for notifications.
    std::string handle_json_rpc_message(const std::string& request_json);

    // Runs blocking stdio loop supporting both Content-Length framing and newline-delimited JSON-RPC.
    int run_stdio(std::istream& in, std::ostream& out);

private:
    IMcpDebugTarget& target_;
};

} // namespace vj::mcp
