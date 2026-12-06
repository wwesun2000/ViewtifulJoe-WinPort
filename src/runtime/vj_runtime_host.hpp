#pragma once

#include "ngc_game_adapter.hpp"
#include "vj_archive_probe.hpp"
#include "vj_audio_ax.hpp"
#include "vj_config.hpp"
#include "vj_dolphin_hle.hpp"
#include "vj_game_adapter.hpp"
#include "vj_gx_fifo.hpp"
#include "vj_gx_types.hpp"
#include "vj_h4m_player.hpp"
#include "vj_input_mapper.hpp"
#include "vj_iso_reader.hpp"
#include "vj_mcp_server.hpp"
#include "vj_ppc_runtime.hpp"
#include "vj_region_compat.hpp"
#include "vj_v11_h4m_av_pacer.hpp"
#include "vj_w7_runtime_live_wiring_hub.hpp"

#ifdef VJ_HAS_GFX
#include "vj_gfx_host.hpp"
#endif
#ifdef VJ_HAS_L10N
#include "vj_dialogue_parser.hpp"
#include "vj_overlay_tracker.hpp"
#include "vj_v11_inplace_mes_tex_replacer.hpp"
#endif

#include <array>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vj::runtime {

// GVFJ08 revision 0. A stage clock sample is valid for one consecutive VI pair.
class GvfjStageCheats {
public:
    void on_field(Memory& mem, const RuntimeConfig& cfg, bool mounted_revival);
private:
    std::optional<uint32_t> previous_tick_;
    uint16_t previous_room_ = 0;
};

class VjRuntimeHost final : public vj::mcp::IMcpDebugTarget {
public:
    static constexpr uint32_t kDefaultFbWidth  = 640u;
    static constexpr uint32_t kDefaultFbHeight = 480u;

    VjRuntimeHost();
    ~VjRuntimeHost() override;

    void set_headless(bool headless) noexcept;
    void set_aspect_mode(ngc::AspectRatioMode mode) noexcept;
    void set_gfx_config(const vj::RuntimeConfig& cfg) noexcept;
    void set_backend(vj::GraphicsBackend backend) noexcept;
    ngc::AspectRatioMode aspect_mode() const noexcept { return aspect_mode_; }
    uint32_t active_audio_sample_rate_hz() const noexcept { return hle_.ai_dsp_sample_rate_hz(); }
    uint32_t apply_card1_widescreen_patch();

    // Phase 3: Multi-region compatibility & safe degradation (JP/US/PAL)
    RegionCompatProfile apply_region_fingerprint(const DiscFingerprint& fp);
    const RegionCompatProfile& region_profile() const noexcept { return region_profile_; }

    // Phase 3: Desktop XInput/Keyboard polling & VjInputMapper configuration
    void configure_input_from_config(const vj::RuntimeConfig& cfg) noexcept;
    void set_desktop_input_sample(uint32_t port, const XInputSample& xinput, const KeyboardSample& keyboard) noexcept;
    VjInputMapper& input_mapper() noexcept { return input_mapper_; }
    const VjInputMapper& input_mapper() const noexcept { return input_mapper_; }

    // Phase 3: HVQM4 (.h4m) 4:3 masked playback bridge
    vj::media::H4mPlayer& h4m_player() noexcept { return h4m_player_; }
    const vj::media::H4mPlayer& h4m_player() const noexcept { return h4m_player_; }
    bool last_frame_was_h4m_43() const noexcept { return last_frame_was_h4m_43_; }

#ifdef VJ_HAS_L10N
    // Phase 3: DEC-022 OverlayScope & single-active-page story dialogue pagination
    void set_overlay_scope_enabled(vj::l10n::OverlayScope scope, bool enabled) noexcept;
    bool is_overlay_scope_enabled(vj::l10n::OverlayScope scope) const noexcept;
    void set_active_dialogue_script(uint32_t guest_ptr, std::string_view utf8_script);
    bool advance_active_dialogue_page() noexcept;
    const vj::l10n::DialoguePaginator& dialogue_paginator() const noexcept { return dialogue_paginator_; }
#endif

    Memory& memory() noexcept { return mem_; }
    const Memory& memory() const noexcept { return mem_; }
    PPCContext& cpu() noexcept { return ctx_; }
    const PPCContext& cpu() const noexcept { return ctx_; }
    PpcInterpreter& interpreter() noexcept { return interp_; }
    const IsoStreamReader& iso() const noexcept { return iso_; }
    const DolLoadInfo& dol_info() const noexcept { return dol_info_; }
    const ngc::NgcGameAdapter& adapter() const noexcept { return adapter_; }
    const VjDolphinHle& hle() const noexcept { return hle_; }
    VjDolphinHle& hle_mut() noexcept { return hle_; }
    const VjAudioAx& audio() const noexcept { return audio_; }

    // Initializes optional DualBackendHost (Vulkan 1.3 -> D3D11 fallback) for live XFB presentation.
    bool ensure_gfx_initialized(std::string& out_info);
    std::string active_gfx_backend_name() const;

    // IMcpDebugTarget implementation
    bool mcp_boot(const std::string& iso_path, std::string& out_msg) override;
    bool mcp_reset(std::string& out_msg) override;
    uint32_t mcp_step_frames(uint32_t count, uint32_t max_insns_per_frame, std::string& out_summary) override;
    bool mcp_inject_pad(const vj::mcp::PadInjectState& pad, std::string& out_msg) override;
    vj::mcp::FramebufferInfo mcp_framebuffer_info() const override;
    bool mcp_save_screenshot_bmp(const std::string& out_path, vj::mcp::FramebufferInfo& out_info, std::string& out_err) const override;
    bool mcp_read_be_u32(uint32_t vaddr, uint32_t& out_val, std::string& out_err) const override;
    bool mcp_write_be_u32(uint32_t vaddr, uint32_t val, std::string& out_err) override;
    vj::mcp::RegSnapshot mcp_read_regs() const override;
    vj::mcp::GxDiagInfo mcp_gx_diag() const override;
    vj::mcp::IsoInfo mcp_iso_info() const override;
    std::vector<std::string> mcp_list_fst(const std::string& filter, size_t limit) const override;
    vj::mcp::L10nDiagInfo mcp_l10n_diag() const override;
    vj::mcp::AudioDiagInfo mcp_audio_diag() const override;
    vj::mcp::RuntimeDiagInfo mcp_runtime_diag() const override;

    void attach_live_wiring_hub(VjW7RuntimeLiveWiringHub* hub) noexcept { live_wiring_hub_ = hub; }
    VjW7RuntimeLiveWiringHub* live_wiring_hub() const noexcept { return live_wiring_hub_; }

    // Self-contained runtime + PPC + AX + HLE + GFX + MCP verification (works with or without ISO).
    bool run_self_smoke_test(const std::string& optional_iso_path, std::string& out_report);

    // Interactive desktop Win32 game loop (opens real Vulkan/D3D11 window, polls gamepad+keyboard, paces ~60Hz).
    int run_desktop_interactive_loop(const std::string& iso_path, uint32_t max_insns_per_frame = 2000000u);

private:
    void register_sdk_hle_hooks();
    void render_diagnostic_xfb(bool present_to_gfx = true);
    void present_xfb_to_gfx_backend(uint32_t src_w, uint32_t src_h, const uint8_t* rgba8, bool display_as_43 = true, bool diagnostic = false);
#ifdef VJ_HAS_GFX
    std::vector<uint8_t> decode_gx_texture(const vj::GXBoundTexture& tex, const vj::GXTlutSlot& tlut);
#endif
    void flush_gx_frame_to_gfx_backend(const ViState& vi);
    void handle_gx_copy_tex(uint32_t dest_vaddr, const GxTexCopyParams& params, bool clear);
    void refresh_fb_readback_if_dirty() const;
    uint64_t compute_fb_fnv1a() const noexcept;
    static std::string find_re_data_file(const std::string& filename);

    IsoStreamReader                         iso_;
    Memory                                  mem_;
    PPCContext                              ctx_;
    PpcInterpreter                          interp_;
    DolLoadInfo                             dol_info_;
    ngc::NgcGameAdapter                     adapter_;
    RegionCompatProfile                     region_profile_{};
    ngc::AspectRatioMode                    aspect_mode_ = ngc::AspectRatioMode::Original_4_3;
    std::array<vj::mcp::PadInjectState, 4>  pads_{};
    VjInputMapper                           input_mapper_{};
    vj::media::H4mPlayer                    h4m_player_{};
    vj::VjV11H4mAvPacer                     h4m_av_pacer_{};
    uint32_t step_frames(uint32_t count, uint32_t max_insns_per_frame, std::string* summary);
    uint64_t audio_phase_thirds_us_ = 0u;
    std::ofstream audio_trace_;
    std::ofstream audio_trace_pcm_;
    VjAudioAx                               audio_;
    VjDolphinHle                            hle_;

    vj::RuntimeConfig                       gfx_cfg_{};
    GvfjStageCheats                         stage_cheats_{};
#ifdef VJ_HAS_GFX
    std::unique_ptr<vj::DualBackendHost>    gfx_host_;
    bool                                    gfx_init_attempted_ = false;
    VjGxFifoDecoder                         gx_decoder_;
    vj::GXFrameData                         presented_geometry_;
    uint64_t                                last_xfb_present_ = 0;
    uint32_t                                gx_frames_presented_ = 0u;
    bool                                    gx_presented_this_frame_ = false;
    std::vector<uint64_t>                   large_tex_diag_keys_;
#endif
#ifdef VJ_HAS_L10N
    struct ObservedFontLine {
        std::string text;
        uint32_t    last_frame = 0u;
    };
    void ensure_l10n_loaded();
    void append_l10n_overlays(vj::GXFrameData& gx_frame);

    vj::l10n::DictionaryStore               l10n_dict_;
    vj::l10n::OverlayTextTracker            l10n_tracker_;
    vj::l10n::DialoguePaginator             dialogue_paginator_;
    vj::VjV11InplaceMesTexReplacer          mes_tex_replacer_{};
    std::vector<ObservedFontLine>           active_font_lines_;
    std::string                             loaded_locale_path_;
    bool                                    l10n_dict_loaded_ = false;
#endif

    mutable std::vector<uint8_t>            fb_rgba_;
    mutable uint32_t                        fb_width_              = kDefaultFbWidth;
    mutable uint32_t                        fb_height_             = kDefaultFbHeight;
    std::array<uint16_t, 4>                 cleared_efb_rect_{};
    uint32_t                                cleared_efb_rgb_ = 0u;
    mutable bool                            fb_readback_dirty_     = false;
    bool                                    headless_              = true;
    bool                                    has_live_game_xfb_     = false;
    bool                                    last_frame_was_h4m_43_ = false;
    uint32_t                                frame_count_           = 0u;
    uint32_t                                overlay_text_count_    = 0u;
    bool                                    dol_loaded_            = false;
    VjW7RuntimeLiveWiringHub*               live_wiring_hub_       = nullptr;
    uint64_t                                prof_run_total_ns_     = 0ull;
    uint64_t                                prof_copy_tex_ns_      = 0ull;
    uint64_t                                prof_flush_ns_         = 0ull;
    uint64_t                                prof_fifo_ns_          = 0ull;
    uint64_t                                prof_audio_ns_         = 0ull;
    uint64_t                                prof_tex_bind_ns_      = 0ull;
    uint32_t                                prof_tex_bind_calls_   = 0u;
    uint32_t                                prof_copy_tex_calls_   = 0u;
    uint32_t                                prof_frames_           = 0u;
    bool                                    perf_trace_enabled_    = false;
    std::unordered_set<uint64_t>            dumped_ci4_hashes_;
};

} // namespace vj::runtime
