#pragma once

#include "ngc_game_adapter.hpp"
#include "vj_audio_ax.hpp"
#include "vj_game_adapter.hpp"
#include "vj_h4m_player.hpp"
#include "vj_input_mapper.hpp"
#include "vj_iso_reader.hpp"
#include "vj_mcp_server.hpp"
#include "vj_ppc_runtime.hpp"

#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace vj::runtime {

struct HleHeapFreeBlock {
    uint32_t addr = 0u;
    uint32_t size = 0u;
};

struct HleHeapStats {
    bool     active             = false;
    uint32_t total_bytes        = 0u;
    uint32_t allocated_bytes    = 0u;
    uint32_t free_bytes         = 0u;
    uint32_t active_allocations = 0u;
    uint32_t free_block_count   = 0u;
    uint64_t total_alloc_calls  = 0ull;
    uint64_t total_free_calls   = 0ull;
    uint64_t coalesced_merges   = 0ull;
};

struct HleHeapState {
    bool                                   active            = false;
    uint32_t                               start             = 0u;
    uint32_t                               end               = 0u;
    uint32_t                               cursor            = 0u;
    std::vector<HleHeapFreeBlock>          free_list;
    std::unordered_map<uint32_t, uint32_t> allocations;
    uint32_t                               allocated_bytes   = 0u;
    uint64_t                               total_alloc_calls = 0ull;
    uint64_t                               total_free_calls  = 0ull;
    uint64_t                               coalesced_merges  = 0ull;
};

struct HleMsgQueue {
    uint32_t msg_array_va = 0u;
    int32_t  capacity     = 0;
    int32_t  first_index  = 0;
    int32_t  used_count   = 0;
};

struct HleAlarm {
    uint32_t alarm_va   = 0u;
    uint32_t handler_va = 0u;
    uint64_t fire_tick  = 0ull;
    bool     active     = false;
};

struct HleDvdOpenFile {
    int32_t     entrynum    = -1;
    uint32_t    disc_offset = 0u;
    uint32_t    length      = 0u;
    std::string path;
};

struct GuestThread {
    uint32_t   thread_va   = 0u;
    uint32_t   entry_va    = 0u;
    uint32_t   stack_top   = 0u;
    uint32_t   stack_size  = 0u;
    int32_t    priority    = 16;
    int32_t    suspend_cnt = 1;
    bool       active      = false;
    bool       exited      = false;
    uint32_t   waiting_mq  = 0u;
    uint32_t   waiting_tq  = 0u;
    PPCContext ctx{};
};

struct ViState {
    bool     initialized      = false;
    bool     black            = true;
    uint32_t fb_width         = 640u;
    uint32_t xfb_height       = 480u;
    uint32_t xfb_vaddr        = 0u;
    uint32_t retrace_cnt      = 0u;
    uint32_t disp_gamma       = 0u;
    uint32_t copy_clear_rgba  = 0x000000FFu;
    uint32_t copy_disp_cnt    = 0u;
};

struct GxBoundTexture {
    uint32_t obj_va   = 0u;
    uint32_t image_va = 0u;
    uint16_t width    = 0u;
    uint16_t height   = 0u;
    uint8_t  format   = 0u;
    uint8_t  wrap_s   = 1u;
    uint8_t  wrap_t   = 1u;
    uint32_t tlut     = 0u;
    uint64_t loads    = 0ull;
};

struct HleCardSlot {
    bool                 mounted       = false;
    bool                 formatted     = false;
    int32_t              last_result   = -3; // CARD_RESULT_NOCARD
    uint32_t             sector_size   = 8192u;
    uint32_t             total_blocks  = 64u; // 64 sectors = 59 user blocks (512 KB)
    std::vector<uint8_t> raw_image;
};

struct H4mBridgeStats {
    bool     seq_active        = false;
    uint32_t init_calls        = 0u;
    uint32_t open_calls        = 0u;
    uint32_t decode_ipic_calls = 0u;
    uint32_t decode_ppic_calls = 0u;
    uint32_t decode_bpic_calls = 0u;
    uint32_t close_calls       = 0u;
    uint32_t frames_emitted    = 0u;
    uint32_t last_width        = 0u;
    uint32_t last_height       = 0u;
};

struct HleStats {
    size_t   hooks_registered = 0u;
    uint64_t total_calls      = 0ull;
    uint32_t vi_retraces      = 0u;
    uint32_t dvd_reads        = 0u;
    uint64_t dvd_bytes_read   = 0ull;
    uint32_t os_reports       = 0u;
    bool     gx_initialized   = false;
    bool     os_initialized   = false;
};

// Converts GameCube big-endian 4:2:2 YUY2 (Y0 U Y1 V) XFB to RGBA8.
// Returns true if any non-black pixel was present in the converted frame.
bool convert_gc_xfb_yuy2_to_rgba8(
    const Memory& mem,
    uint32_t xfb_vaddr,
    uint32_t width,
    uint32_t height,
    std::vector<uint8_t>& out_rgba8
);

struct GxTexCopyParams {
    uint16_t src_x   = 0u;
    uint16_t src_y   = 0u;
    uint16_t src_w   = 640u;
    uint16_t src_h   = 448u;
    uint16_t dst_w   = 320u;
    uint16_t dst_h   = 224u;
    uint32_t dst_fmt = 6u; // GX_TF_RGBA8
    bool     mipmap  = false;
};

class VjDolphinHle {
public:
    static constexpr uint64_t kGcTicksPerFrame60Hz = 675000ull; // 40.5 MHz TimeBase / 60 Hz
    static constexpr uint32_t kCardSectorSize      = 8192u;
    static constexpr uint32_t kCard59TotalBlocks   = 64u;       // 512 KB raw GC MemCard
    static constexpr uint32_t kCard251TotalBlocks  = 256u;      // 2 MB raw GC MemCard
    static constexpr uint32_t kCardSystemBlocks    = 5u;        // Header + Dir(2) + FAT(2)

    using RetraceCallback = std::function<void(const ViState&, const std::vector<uint8_t>&, bool has_live_pixels)>;
    using GxLoadTexCallback = std::function<void(uint32_t map_id, const GxBoundTexture& tex)>;
    using GxLoadTlutCallback = std::function<void(uint32_t tlut_name, uint32_t data_vaddr, uint32_t format, uint16_t num_entries)>;
    using GxTexCoordScaleCallback = std::function<void(uint32_t coord, bool enabled, uint16_t s_scale, uint16_t t_scale)>;
    using GxCopyDispCallback = std::function<void(const ViState& vi, bool clear_efb)>;
    using GxCopyTexCallback = std::function<void(uint32_t dest_vaddr, const GxTexCopyParams& params, bool clear)>;
    using FontDrawCallback  = std::function<void(const std::string& utf8_text, uint32_t str_va, uint32_t image_va)>;
    using FontTranslateCallback = std::function<std::string(const std::string& utf8_source)>;
    using PadMotorCallback  = std::function<void(uint32_t port, PadMotorCommand command, const XInputRumbleOutput& rumble)>;
    using H4mFrameCallback  = std::function<void(uint32_t width, uint32_t height, const std::vector<uint8_t>& rgba8, bool display_as_43)>;

    VjDolphinHle(
        const IsoStreamReader& iso,
        VjAudioAx& audio,
        const std::array<vj::mcp::PadInjectState, 4>& pads
    );

    void reset(uint32_t arena_lo, uint32_t arena_hi);
    void set_aspect_mode(ngc::AspectRatioMode mode) noexcept { aspect_mode_ = mode; }
    void set_xfb_defer_query(std::function<bool()> query) { may_defer_xfb_ = std::move(query); }
    void set_xfb_reuse_query(std::function<bool()> query) { may_reuse_xfb_ = std::move(query); }
    void set_skip_progscan_prompt(bool skip) noexcept { skip_progscan_prompt_ = skip; }
    void set_card_save_path(const std::string& rel_path) { card_save_path_ = rel_path.empty() ? "saves/card_a.raw" : rel_path; }
    const std::string& card_save_path() const noexcept { return card_save_path_; }

    // Input mapper & live desktop XInput/Keyboard state (merged with MCP inject_pad in PADRead)
    void set_input_mapper(VjInputMapper* mapper) noexcept { input_mapper_ = mapper; }
    void set_live_input_sample(uint32_t port, const XInputSample& xinput, const KeyboardSample& keyboard) noexcept;
    void set_pad_motor_callback(PadMotorCallback cb) { on_pad_motor_ = std::move(cb); }
    PadMotorCommand last_motor_command(uint32_t port) const noexcept;
    XInputRumbleOutput last_rumble_output(uint32_t port) const noexcept;

    // HVQM4 (.h4m) FMV player bridge & 4:3 masked frame presentation callback
    void set_h4m_player(vj::media::H4mPlayer* player) noexcept { h4m_player_ = player; }
    void set_h4m_frame_callback(H4mFrameCallback cb) { on_h4m_frame_ = std::move(cb); }
    H4mBridgeStats h4m_bridge_stats() const noexcept { return h4m_stats_; }

    void set_gx_retrace_presenter(std::function<bool(const ViState&)> cb) { present_gx_retrace_ = std::move(cb); }
    void set_retrace_callback(RetraceCallback cb) { on_retrace_ = std::move(cb); }
    void set_gx_load_tex_callback(GxLoadTexCallback cb) { on_gx_load_tex_ = std::move(cb); }
    void set_gx_load_tlut_callback(GxLoadTlutCallback cb) { on_gx_load_tlut_ = std::move(cb); }
    void set_gx_tex_coord_scale_callback(GxTexCoordScaleCallback cb) { on_gx_tex_coord_scale_ = std::move(cb); }
    void set_gx_copy_disp_callback(GxCopyDispCallback cb) { on_gx_copy_disp_ = std::move(cb); }
    void set_gx_copy_tex_callback(GxCopyTexCallback cb) { on_gx_copy_tex_ = std::move(cb); }
    void set_font_draw_callback(FontDrawCallback cb) { on_font_draw_ = std::move(cb); }
    void set_font_translate_callback(FontTranslateCallback cb) { on_font_translate_ = std::move(cb); }
    uint32_t translated_font_texels() const noexcept { return translated_font_texels_; }

    // Registers verified GVFJ08 SDK entry-point anchors from include/vj_game_adapter.hpp.
    size_t register_anchors(PpcInterpreter& interp, const vj::SdkAnchorMap& anchors);

    // Dynamically resolves additional Dolphin SDK symbols by name from re_data/vj_sdk_matches.json
    // (or re_data/vj_text_symbols.json). Zero hardcoded foreign addresses; every hooked entry is verified.
    size_t register_from_sdk_matches_json(PpcInterpreter& interp, const std::string& json_path);

    // Binds a single verified SDK symbol by name at a caller-supplied verified address.
    bool register_sdk_hook(PpcInterpreter& interp, const std::string& name, uint32_t vaddr) {
        return register_named_hook(interp, name, vaddr);
    }

    const ViState& vi_state() const noexcept { return vi_; }
    const std::array<GxBoundTexture, 8>& gx_bound_textures() const noexcept { return gx_bound_textures_; }
    uint32_t ai_dsp_sample_rate() const noexcept { return ai_dsp_sample_rate_; }
    uint32_t ai_dsp_sample_rate_hz() const noexcept { return (ai_dsp_sample_rate_ == 1u) ? 48000u : 32000u; }
    uint32_t gx_copy_tex_count() const noexcept { return gx_copy_tex_cnt_; }
    bool card_mounted(int32_t chan) const noexcept {
        return (chan >= 0 && chan < 2) ? card_slots_[static_cast<size_t>(chan)].mounted : false;
    }
    HleStats stats() const noexcept;
    HleHeapStats heap_stats(int32_t heap_id) const noexcept;
    uint32_t arena_lo() const noexcept { return arena_lo_; }
    uint32_t arena_hi() const noexcept { return arena_hi_; }
    uint32_t pending_dvd_callback_count() const noexcept {
        return static_cast<uint32_t>(pending_dvd_callbacks_.size());
    }
    const std::deque<GuestThread>& guest_threads() const noexcept { return guest_threads_; }
    uint32_t blocking_msg_spins() const noexcept { return blocking_msg_spins_; }
    uint32_t blocking_msg_timeouts() const noexcept { return blocking_msg_timeouts_; }
    std::string recent_call_trace(size_t max_entries = 12u) const;
    void service_ai_interrupt(const PpcInterpreter& interp, PPCContext& ctx, Memory& mem, bool completed);
    void tick_ax_callback(const PpcInterpreter& interp, PPCContext& ctx, Memory& mem);
    void flush_pending_callbacks(const PpcInterpreter& interp, PPCContext& ctx, Memory& mem);

private:
    bool register_named_hook(PpcInterpreter& interp, const std::string& name, uint32_t vaddr);
    void record_call(const std::string& name);
    void record_call_fast(uint16_t hook_id);
    void init_sram_buffer(Memory& mem) const;
    GuestThread* find_guest_thread(uint32_t thread_va);
    static void sync_thread_to_ram(const GuestThread& t, Memory& mem, uint16_t state);
    bool run_worker_slices(const PpcInterpreter& interp, Memory& mem, uint32_t max_insns_per_thread = 100000u);
    static void hle_return(PPCContext& ctx) noexcept { ctx.pc = ctx.lr & 0xFFFFFFFCu; }
    static void invoke_guest_callback(
        const PpcInterpreter& interp,
        PPCContext& ctx,
        Memory& mem,
        uint32_t cb_va,
        uint32_t arg0,
        uint32_t arg1
    );
    static std::string format_os_report(const PPCContext& ctx, const Memory& mem);
    uint32_t alloc_from_heap(int32_t heap_id, uint32_t size);
    bool free_to_heap(int32_t heap_id, uint32_t ptr);

    // Virtual GameCube Memory Card (59-block / 251-block raw format)
    bool card_ensure_image(int32_t chan, bool format_if_missing);
    bool card_flush_image(int32_t chan);
    int32_t card_find_file_entry(int32_t chan, const std::string& filename) const;
    int32_t card_find_by_fileno(int32_t chan, int32_t file_no) const;
    int32_t card_create_file(int32_t chan, const std::string& filename, uint32_t byte_size, int32_t& out_file_no);
    int32_t card_delete_file(int32_t chan, const std::string& filename);
    int32_t card_read_file(int32_t chan, int32_t file_no, Memory& mem, uint32_t dst_va, uint32_t length, uint32_t offset);
    int32_t card_write_file(int32_t chan, int32_t file_no, const Memory& mem, uint32_t src_va, uint32_t length, uint32_t offset);
    uint16_t card_free_blocks_count(int32_t chan) const;

    const IsoStreamReader&                        iso_;
    VjAudioAx&                                    audio_;
    const std::array<vj::mcp::PadInjectState, 4>& pads_;
    VjInputMapper*                                input_mapper_ = nullptr;
    std::array<XInputSample, 4>                   live_xinput_{};
    std::array<KeyboardSample, 4>                 live_keyboard_{};
    std::array<PadMotorCommand, 4>                last_motor_cmd_{
        PadMotorCommand::Stop, PadMotorCommand::Stop, PadMotorCommand::Stop, PadMotorCommand::Stop
    };
    std::array<XInputRumbleOutput, 4>             last_rumble_{};
    PadMotorCallback                              on_pad_motor_;
    vj::media::H4mPlayer*                         h4m_player_ = nullptr;
    H4mFrameCallback                              on_h4m_frame_;
    uint32_t                                      movie_audio_file_ = 0;
    H4mBridgeStats                                h4m_stats_{};
    uint64_t                                      h4m_next_pts_usec_ = 0ull;
    std::vector<uint8_t>                          h4m_frame_rgba_scratch_;
    std::vector<int16_t>                          h4m_pcm_scratch_;

    RetraceCallback                               on_retrace_;
    std::function<bool(const ViState&)>           present_gx_retrace_;
    std::vector<uint8_t>                          xfb_rgba_scratch_;
    GxLoadTexCallback                             on_gx_load_tex_;
    GxLoadTlutCallback                            on_gx_load_tlut_;
    GxTexCoordScaleCallback                       on_gx_tex_coord_scale_;
    GxCopyDispCallback                            on_gx_copy_disp_;
    GxCopyTexCallback                             on_gx_copy_tex_;
    FontDrawCallback                              on_font_draw_;
    FontTranslateCallback                         on_font_translate_;
    ngc::AspectRatioMode                          aspect_mode_ = ngc::AspectRatioMode::Original_4_3;
    std::function<bool()> may_reuse_xfb_;
    std::function<bool()> may_defer_xfb_;
    uint32_t previous_xfb_width_ = 0;
    std::vector<uint8_t> previous_xfb_;
    bool                                          skip_progscan_prompt_ = false;
    std::string                                   card_save_path_ = "saves/card_a.raw";

    uint32_t arena_lo_        = 0x80340000u;
    uint32_t arena_hi_        = 0x817C0000u;
    int32_t  curr_heap_       = 0;
    uint32_t gx_fifo_obj_va_  = 0x817E0000u;
    uint32_t ax_vpb_next_va_  = 0x817D0000u;
    uint32_t fake_sram_va_          = 0x817C8000u;
    uint32_t fake_thread_va_        = 0x817C8100u;
    uint32_t active_thread_va_      = 0x817C8100u;
    bool     in_worker_slice_       = false;
    bool     thread_preempt_req_    = false;
    uint32_t blocking_msg_spins_    = 0u;
    uint32_t blocking_msg_timeouts_ = 0u;
    uint32_t vi_pre_retrace_cb_va_  = 0u;
    uint32_t vi_post_retrace_cb_va_ = 0u;
    uint32_t ax_user_cb_va_         = 0u;
    bool ai_irq_pending_ = false;
    uint32_t ai_dma_cb_va_          = 0u;
    uint64_t shared_tb_ticks_       = 0ull;
    uint32_t gx_tex_region_cb_va_   = 0u;
    uint32_t gx_tlut_region_cb_va_  = 0u;
    uint32_t gx_draw_sync_cb_va_    = 0u;
    uint32_t gx_draw_done_cb_va_    = 0u;
    uint32_t ai_dsp_sample_rate_    = 0u; // SDK selector (inverse of the AI control register bit)
    uint32_t gx_copy_tex_cnt_       = 0u;
    uint64_t gx_tex_loads_          = 0ull;
    uint64_t gx_tlut_loads_         = 0ull;

    struct PendingDvdCallback {
        uint32_t cb_va = 0u;
        uint32_t arg0  = 0u;
        uint32_t arg1  = 0u;
    };

    std::array<HleCardSlot, 2>                    card_slots_{};
    std::array<bool, 64u>                         ax_vpb_used_{};
    std::vector<PendingDvdCallback>               pending_dvd_callbacks_;
    std::array<HleHeapState, 16>                  heaps_{};
    std::array<GxBoundTexture, 8>                 gx_bound_textures_{};
    std::unordered_map<uint32_t, uint32_t>        gx_tlut_objs_;
    std::deque<GuestThread>                       guest_threads_;
    std::unordered_map<uint32_t, HleMsgQueue>     msg_queues_;
    std::unordered_map<uint32_t, HleAlarm>        alarms_;
    std::unordered_map<uint32_t, HleDvdOpenFile>  open_files_;
    std::unordered_map<std::string, uint64_t>     call_counts_;
    std::vector<std::string>                      recent_distinct_calls_;
    std::unordered_map<std::string, uint16_t>     hook_name_to_id_;
    std::vector<std::string>                      hook_id_names_;
    std::vector<uint64_t>                         hook_id_counts_;
    std::array<uint16_t, 32>                      recent_hook_ring_{};
    uint32_t                                      recent_hook_count_ = 0u;
    uint16_t                                      last_recent_hook_id_ = 0xFFFFu;
    std::unordered_set<std::string>               logged_font_strings_;
    uint32_t                                      last_font_next_va_ = 0u;
    uint32_t                                      font_texel_calls_  = 0u;
    uint32_t                                      translated_font_texels_ = 0u;
    std::vector<uint32_t>                         active_font_codepoints_;
    size_t                                        active_font_cp_idx_ = 0u;
    uint32_t                                      active_font_orig_end_va_ = 0u;
    ViState                                       vi_{};
    GxTexCopyParams                               tex_copy_params_{};

    size_t   hooks_registered_ = 0u;
    uint64_t total_calls_      = 0ull;
    uint32_t dvd_reads_        = 0u;
    uint64_t dvd_bytes_read_   = 0ull;
    uint32_t os_reports_       = 0u;
    bool     gx_initialized_   = false;
    bool     os_initialized_   = false;
};

} // namespace vj::runtime
