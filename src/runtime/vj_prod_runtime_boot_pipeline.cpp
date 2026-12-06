#include "vj_prod_runtime_boot_pipeline.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace vj::runtime {

namespace {

bool is_valid_game_id_string(std::string_view gid) noexcept {
    if (gid.size() != 6u) {
        return false;
    }
    for (const char ch : gid) {
        const bool alnum = (ch >= '0' && ch <= '9') || (ch >= 'A' && ch <= 'Z');
        if (!alnum) {
            return false;
        }
    }
    return true;
}

} // namespace

VjProdRuntimeBootPipeline::VjProdRuntimeBootPipeline() noexcept
    : sdk_anchors_(vj::make_gvfj08_sdk_anchors()),
      data_anchors_(vj::make_gvfj08_data_anchors()) {
    vi_timing_ = resolve_vi_timing(VideoStandard::Ntsc60);
    refresh_render_dimensions();
}

void VjProdRuntimeBootPipeline::configure(const BootPipelineConfig& cfg) noexcept {
    config_ = cfg;
    config_.internal_scale_factor = (std::max)(
        kMinInternalScale,
        (std::min)(kMaxInternalScale, config_.internal_scale_factor));
    refresh_render_dimensions();
}

void VjProdRuntimeBootPipeline::set_aspect_profile(ProdAspectProfile profile) noexcept {
    config_.aspect_profile = profile;
    refresh_render_dimensions();
}

void VjProdRuntimeBootPipeline::set_aspect_mode(ngc::AspectRatioMode mode) noexcept {
    if (mode == ngc::AspectRatioMode::Original_4_3) {
        config_.aspect_profile = ProdAspectProfile::Standard43;
    } else if (mode == ngc::AspectRatioMode::Ultrawide_21_9) {
        config_.aspect_profile = ProdAspectProfile::Ultrawide219;
    } else {
        config_.aspect_profile = ProdAspectProfile::Widescreen169;
    }
    status_.active_aspect_ratio = ngc::resolve_target_aspect_ratio(mode);
    refresh_render_dimensions();
}

bool VjProdRuntimeBootPipeline::boot_from_boot_bin(
    const uint8_t* boot_bin,
    size_t boot_len,
    uint32_t bi2_region,
    uint32_t text_size,
    uint32_t dol_crc32,
    const BootMemoryCallbacks* mem_cb,
    std::string& out_error
) {
    DiscFingerprint fp{};
    if (!parse_boot_bin_fingerprint(boot_bin, boot_len, bi2_region, config_.prefer_pal60, fp)) {
        stage_ = BootPipelineStage::Faulted;
        status_.stage = stage_;
        status_.is_booted = false;
        out_error = "Invalid GameCube boot.bin header: magic mismatch or non-alphanumeric Game ID.";
        return false;
    }
    fp.text_size = text_size;
    fp.dol_crc32 = dol_crc32;
    return boot_from_fingerprint(fp, mem_cb, out_error);
}

bool VjProdRuntimeBootPipeline::boot_from_fingerprint(
    const DiscFingerprint& fp,
    const BootMemoryCallbacks* mem_cb,
    std::string& out_error
) {
    out_error.clear();
    if (!is_valid_game_id_string(fp.game_id)) {
        stage_ = BootPipelineStage::Faulted;
        status_.stage = stage_;
        status_.is_booted = false;
        out_error = "DiscFingerprint game_id must be exactly 6 uppercase ASCII alphanumeric characters.";
        return false;
    }

    // Stage 1: Probe
    fingerprint_ = fp;
    stage_ = BootPipelineStage::Probed;

    // Stage 2: Region compatibility & safe degradation
    region_profile_ = resolve_region_compat(fingerprint_);
    stage_ = BootPipelineStage::RegionResolved;

    // Stage 3: VI timing resolution
    vi_timing_ = region_profile_.vi_timing;
    stage_ = BootPipelineStage::ViConfigured;

    // Stage 4: Adapter Card 1-4 synthesis & sanitization
    adapter_ = sanitize_adapter_for_region(vj::make_gvfj08_adapter(), region_profile_);
    patch_report_ = CardPatchReport{};
    evaluate_card_patch_state();

    if (mem_cb != nullptr) {
        (void)apply_card1_aspect_patch(*mem_cb);
    }
    stage_ = BootPipelineStage::AdapterPatched;

    // Stage 5: Ready
    ++boot_generation_;
    stage_ = BootPipelineStage::Ready;

    status_.stage           = stage_;
    status_.is_booted       = true;
    status_.is_degraded     = !region_profile_.allow_static_text_hooks;
    status_.game_id         = fingerprint_.game_id;
    status_.revision        = fingerprint_.revision;
    status_.bi2_region      = fingerprint_.bi2_region;
    status_.text_span_bytes = fingerprint_.text_size;
    status_.dol_crc32       = fingerprint_.dol_crc32;
    status_.boot_generation = boot_generation_;
    refresh_render_dimensions();
    format_diagnostic_summary();
    return true;
}

uint32_t VjProdRuntimeBootPipeline::apply_card1_aspect_patch(const BootMemoryCallbacks& mem_cb) {
    patch_report_.card1_aspect_patched_count = 0u;
    patch_report_.card1_entries = {};

    const uint32_t addrs[2] = {
        data_anchors_.persp_aspect_main_va,
        data_anchors_.persp_aspect_light_va
    };
    for (size_t i = 0u; i < 2u; ++i) {
        patch_report_.card1_entries[i].vaddr = addrs[i];
    }

    if (!region_profile_.allow_static_text_hooks) {
        return 0u;
    }
    if (!mem_cb.is_valid_range || !mem_cb.read_f32 || !mem_cb.write_f32) {
        return 0u;
    }

    const float target_aspect = aspect_ratio_for(config_.aspect_profile);
    uint32_t patched = 0u;
    for (size_t i = 0u; i < 2u; ++i) {
        const uint32_t va = addrs[i];
        if (!mem_cb.is_valid_range(va, 4u)) {
            continue;
        }
        const float cur = mem_cb.read_f32(va);
        patch_report_.card1_entries[i].previous_value = cur;
        if (std::isfinite(cur) && cur >= kMinValidAspect && cur <= kMaxValidAspect) {
            if (mem_cb.write_f32(va, target_aspect)) {
                patch_report_.card1_entries[i].patched_value = target_aspect;
                patch_report_.card1_entries[i].applied       = true;
                ++patched;
            }
        }
    }
    patch_report_.card1_aspect_patched_count = patched;
    if (stage_ == BootPipelineStage::Ready) {
        format_diagnostic_summary();
    }
    return patched;
}

bool VjProdRuntimeBootPipeline::switch_pal_frequency(bool prefer_pal60) noexcept {
    if (stage_ != BootPipelineStage::Ready || !region_profile_.supports_pal50 || !region_profile_.supports_pal60) {
        return false;
    }
    config_.prefer_pal60      = prefer_pal60;
    fingerprint_.prefer_pal60 = prefer_pal60;
    region_profile_           = resolve_region_compat(fingerprint_);
    vi_timing_                = region_profile_.vi_timing;
    format_diagnostic_summary();
    return true;
}

void VjProdRuntimeBootPipeline::shutdown_and_reset() noexcept {
    stage_          = BootPipelineStage::Unmounted;
    fingerprint_    = DiscFingerprint{};
    region_profile_ = RegionCompatProfile{};
    vi_timing_      = resolve_vi_timing(VideoStandard::Ntsc60);
    adapter_        = ngc::NgcGameAdapter{};
    patch_report_   = CardPatchReport{};
    status_         = BootPipelineStatus{};
    ++reset_count_;
    refresh_render_dimensions();
}

void VjProdRuntimeBootPipeline::refresh_render_dimensions() noexcept {
    status_.active_aspect_ratio = aspect_ratio_for(config_.aspect_profile);
    status_.render_width        = compute_render_width(config_.aspect_profile, config_.internal_scale_factor);
    status_.render_height       = compute_render_height(config_.internal_scale_factor);
}

void VjProdRuntimeBootPipeline::evaluate_card_patch_state() noexcept {
    patch_report_.card1_cinesco_hook_enabled = (adapter_.widescreen.cinesco_draw_fn_addr != 0u);
    patch_report_.card2_font_hook_enabled    = (adapter_.localization.font_draw_entry_addr != 0u);
    patch_report_.card3_audio_ax_verified    =
        (adapter_.audio.driver_kind == ngc::AudioDriverKind::Dolphin_AX) &&
        (adapter_.audio.dsp_subframe_samples == 160u) &&
        adapter_.audio.immediate_end_wrap;
    patch_report_.card3_dsp_subframe_samples = adapter_.audio.dsp_subframe_samples;
    patch_report_.card4_iso_bounds_verified  =
        (adapter_.iso_and_input.text_section_start == 0x80003100u) &&
        (adapter_.iso_and_input.text_section_end == 0x801F6760u) &&
        (adapter_.iso_and_input.text_section_end > adapter_.iso_and_input.text_section_start);
    patch_report_.card4_pad_hook_enabled     = (adapter_.iso_and_input.pad_data_addr != 0u);
}

void VjProdRuntimeBootPipeline::format_diagnostic_summary() {
    char buf[320];
    std::snprintf(
        buf,
        sizeof(buf),
        "Game=%s rev=%u bi2=%u std=%u hz=%.2f degraded=%u card1=%u/%u scale=%ux (%ux%u)",
        status_.game_id.c_str(),
        static_cast<unsigned>(status_.revision),
        static_cast<unsigned>(status_.bi2_region),
        static_cast<unsigned>(vi_timing_.vi_tv_format),
        vi_timing_.refresh_hz,
        status_.is_degraded ? 1u : 0u,
        static_cast<unsigned>(patch_report_.card1_aspect_patched_count),
        2u,
        static_cast<unsigned>(config_.internal_scale_factor),
        static_cast<unsigned>(status_.render_width),
        static_cast<unsigned>(status_.render_height));
    status_.diagnostic_summary = buf;
}

} // namespace vj::runtime
