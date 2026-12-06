#pragma once

#include "vj_game_adapter.hpp"
#include "vj_region_compat.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

namespace vj::runtime {

enum class BootPipelineStage : uint8_t {
    Unmounted      = 0u,
    Probed         = 1u,
    RegionResolved = 2u,
    ViConfigured   = 3u,
    AdapterPatched = 4u,
    Ready          = 5u,
    Faulted        = 6u
};

enum class ProdAspectProfile : uint8_t {
    Standard43    = 0u,
    Widescreen169 = 1u,
    Ultrawide219  = 2u
};

struct Card1PatchEntry {
    uint32_t vaddr          = 0u;
    float    previous_value = 0.0f;
    float    patched_value  = 0.0f;
    bool     applied        = false;
};

struct CardPatchReport {
    uint32_t                       card1_aspect_patched_count = 0u;
    std::array<Card1PatchEntry, 2> card1_entries{};
    bool                           card1_cinesco_hook_enabled = false;
    bool                           card2_font_hook_enabled    = false;
    bool                           card3_audio_ax_verified    = false;
    uint32_t                       card3_dsp_subframe_samples = 0u;
    bool                           card4_iso_bounds_verified  = false;
    bool                           card4_pad_hook_enabled     = false;
};

struct BootPipelineConfig {
    ProdAspectProfile aspect_profile        = ProdAspectProfile::Standard43;
    bool              prefer_pal60          = true;
    bool              headless              = true;
    uint32_t          internal_scale_factor = 1u;
};

struct BootPipelineStatus {
    BootPipelineStage stage               = BootPipelineStage::Unmounted;
    bool              is_booted           = false;
    bool              is_degraded         = false;
    std::string       game_id;
    uint8_t           revision            = 0u;
    uint32_t          bi2_region          = 0u;
    uint32_t          text_span_bytes     = 0u;
    uint32_t          dol_crc32           = 0u;
    float             active_aspect_ratio = 4.0f / 3.0f;
    uint32_t          render_width        = 640u;
    uint32_t          render_height       = 480u;
    uint64_t          boot_generation     = 0u;
    std::string       diagnostic_summary;
};

struct BootMemoryCallbacks {
    std::function<bool(uint32_t, uint32_t)> is_valid_range;
    std::function<float(uint32_t)>          read_f32;
    std::function<bool(uint32_t, float)>    write_f32;
};

class VjProdRuntimeBootPipeline {
public:
    static constexpr uint32_t kMinInternalScale = 1u;
    static constexpr uint32_t kMaxInternalScale = 6u;
    static constexpr float    kMinValidAspect   = 1.0f;
    static constexpr float    kMaxValidAspect   = 4.0f;

    VjProdRuntimeBootPipeline() noexcept;
    ~VjProdRuntimeBootPipeline() = default;

    void configure(const BootPipelineConfig& cfg) noexcept;
    void set_aspect_profile(ProdAspectProfile profile) noexcept;
    void set_aspect_mode(ngc::AspectRatioMode mode) noexcept;

    bool boot_from_boot_bin(
        const uint8_t* boot_bin,
        size_t boot_len,
        uint32_t bi2_region,
        uint32_t text_size,
        uint32_t dol_crc32,
        const BootMemoryCallbacks* mem_cb,
        std::string& out_error
    );

    bool boot_from_fingerprint(
        const DiscFingerprint& fp,
        const BootMemoryCallbacks* mem_cb,
        std::string& out_error
    );

    uint32_t apply_card1_aspect_patch(const BootMemoryCallbacks& mem_cb);
    bool switch_pal_frequency(bool prefer_pal60) noexcept;
    void shutdown_and_reset() noexcept;

    template <typename HostT, typename IsoT>
    bool wire_from_host_iso(
        HostT& host,
        const IsoT& iso,
        uint32_t text_size,
        std::string& out_error
    ) {
        if (!iso.is_open()) {
            out_error = "ISO reader is not open.";
            stage_ = BootPipelineStage::Faulted;
            status_.stage = stage_;
            status_.is_booted = false;
            return false;
        }
        DiscFingerprint fp{};
        fp.game_id        = iso.game_id();
        fp.revision       = iso.revision();
        fp.bi2_region     = iso.region_code();
        fp.text_size      = text_size;
        fp.apploader_date = iso.apploader_date();
        fp.prefer_pal60   = config_.prefer_pal60;

        BootMemoryCallbacks cb{};
        cb.is_valid_range = [&host](uint32_t va, uint32_t len) {
            return host.memory().is_valid_range(va, len);
        };
        cb.read_f32 = [&host](uint32_t va) {
            return host.memory().read_f32(va);
        };
        cb.write_f32 = [&host](uint32_t va, float val) {
            return host.memory().write_f32(va, val);
        };

        if (!boot_from_fingerprint(fp, &cb, out_error)) {
            return false;
        }
        (void)host.apply_region_fingerprint(fp);
        return true;
    }

    [[nodiscard]] BootPipelineStage stage() const noexcept { return stage_; }
    [[nodiscard]] const BootPipelineConfig& config() const noexcept { return config_; }
    [[nodiscard]] const BootPipelineStatus& status() const noexcept { return status_; }
    [[nodiscard]] const DiscFingerprint& fingerprint() const noexcept { return fingerprint_; }
    [[nodiscard]] const RegionCompatProfile& region_profile() const noexcept { return region_profile_; }
    [[nodiscard]] const ViTimingParams& vi_timing() const noexcept { return vi_timing_; }
    [[nodiscard]] const ngc::NgcGameAdapter& adapter() const noexcept { return adapter_; }
    [[nodiscard]] const vj::SdkAnchorMap& sdk_anchors() const noexcept { return sdk_anchors_; }
    [[nodiscard]] const vj::Gvfj08DataAnchors& data_anchors() const noexcept { return data_anchors_; }
    [[nodiscard]] const CardPatchReport& card_patch_report() const noexcept { return patch_report_; }
    [[nodiscard]] uint64_t reset_count() const noexcept { return reset_count_; }

    static constexpr float aspect_ratio_for(ProdAspectProfile profile) noexcept {
        if (profile == ProdAspectProfile::Standard43) {
            return 4.0f / 3.0f;
        }
        if (profile == ProdAspectProfile::Ultrawide219) {
            return 21.0f / 9.0f;
        }
        return 16.0f / 9.0f;
    }

    static constexpr uint32_t compute_render_width(ProdAspectProfile profile, uint32_t scale) noexcept {
        const uint32_t clamped = (scale < kMinInternalScale) ? kMinInternalScale
                               : ((scale > kMaxInternalScale) ? kMaxInternalScale : scale);
        if (profile == ProdAspectProfile::Standard43) {
            return 640u * clamped;
        }
        if (profile == ProdAspectProfile::Ultrawide219) {
            return 1120u * clamped;
        }
        return 854u * clamped;
    }

    static constexpr uint32_t compute_render_height(uint32_t scale) noexcept {
        const uint32_t clamped = (scale < kMinInternalScale) ? kMinInternalScale
                               : ((scale > kMaxInternalScale) ? kMaxInternalScale : scale);
        return 480u * clamped;
    }

private:
    void refresh_render_dimensions() noexcept;
    void evaluate_card_patch_state() noexcept;
    void format_diagnostic_summary();

    BootPipelineConfig    config_{};
    BootPipelineStage     stage_          = BootPipelineStage::Unmounted;
    DiscFingerprint       fingerprint_{};
    RegionCompatProfile   region_profile_{};
    ViTimingParams        vi_timing_{};
    ngc::NgcGameAdapter   adapter_{};
    vj::SdkAnchorMap      sdk_anchors_{};
    vj::Gvfj08DataAnchors data_anchors_{};
    CardPatchReport       patch_report_{};
    BootPipelineStatus    status_{};
    uint64_t              boot_generation_ = 0u;
    uint64_t              reset_count_     = 0u;
};

} // namespace vj::runtime
