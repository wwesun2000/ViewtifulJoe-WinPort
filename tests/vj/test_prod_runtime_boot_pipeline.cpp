#include "vj_prod_runtime_boot_pipeline.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>
#include <unordered_map>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

struct MockGuestMemory {
    std::unordered_map<uint32_t, float> floats;

    vj::runtime::BootMemoryCallbacks callbacks() {
        vj::runtime::BootMemoryCallbacks cb{};
        cb.is_valid_range = [this](uint32_t va, uint32_t len) {
            return len == 4u && floats.find(va) != floats.end();
        };
        cb.read_f32 = [this](uint32_t va) {
            const auto it = floats.find(va);
            return (it != floats.end()) ? it->second : 0.0f;
        };
        cb.write_f32 = [this](uint32_t va, float val) {
            const auto it = floats.find(va);
            if (it == floats.end()) {
                return false;
            }
            it->second = val;
            return true;
        };
        return cb;
    }
};

std::array<uint8_t, 64> make_boot_bin(const char* game_id, uint8_t revision, uint32_t magic) {
    std::array<uint8_t, 64> buf{};
    for (size_t i = 0u; i < 6u; ++i) {
        buf[i] = static_cast<uint8_t>(game_id[i]);
    }
    buf[0x07] = revision;
    buf[0x1C] = static_cast<uint8_t>((magic >> 24u) & 0xFFu);
    buf[0x1D] = static_cast<uint8_t>((magic >> 16u) & 0xFFu);
    buf[0x1E] = static_cast<uint8_t>((magic >> 8u) & 0xFFu);
    buf[0x1F] = static_cast<uint8_t>(magic & 0xFFu);
    return buf;
}

bool approx_eq(float a, float b, float eps = 1e-4f) noexcept {
    return std::fabs(a - b) <= eps;
}

} // namespace

int main() {
    using namespace vj::runtime;

    // 1. Default unmounted state & config clamping
    VjProdRuntimeBootPipeline pipe;
    CHECK(pipe.stage() == BootPipelineStage::Unmounted);
    CHECK(!pipe.status().is_booted);
    CHECK(pipe.reset_count() == 0u);

    BootPipelineConfig cfg{};
    cfg.aspect_profile        = ProdAspectProfile::Widescreen169;
    cfg.prefer_pal60          = true;
    cfg.headless              = true;
    cfg.internal_scale_factor = 99u; // should clamp to 6
    pipe.configure(cfg);
    CHECK(pipe.config().internal_scale_factor == 6u);
    CHECK(pipe.status().render_width == 854u * 6u);
    CHECK(pipe.status().render_height == 480u * 6u);

    // 2. Reject corrupt boot.bin magic and invalid Game ID
    std::string err;
    const auto bad_magic = make_boot_bin("GVFJ08", 0u, 0xDEADBEEFu);
    CHECK(!pipe.boot_from_boot_bin(bad_magic.data(), bad_magic.size(), 0u, kGvfj08Rev0ExpectedTextSpan, 0u, nullptr, err));
    CHECK(pipe.stage() == BootPipelineStage::Faulted);
    CHECK(!err.empty());

    const auto bad_gid = make_boot_bin("gv-j08", 0u, kGameCubeDvdMagic);
    CHECK(!pipe.boot_from_boot_bin(bad_gid.data(), bad_gid.size(), 0u, kGvfj08Rev0ExpectedTextSpan, 0u, nullptr, err));
    CHECK(pipe.stage() == BootPipelineStage::Faulted);

    // 3. Verified GVFJ08 Rev 0 (NTSC-J) clean boot + Card 1-4 patches
    MockGuestMemory mem;
    const auto anchors = vj::make_gvfj08_data_anchors();
    mem.floats[anchors.persp_aspect_main_va]  = 4.0f / 3.0f;
    mem.floats[anchors.persp_aspect_light_va] = 4.0f / 3.0f;
    auto cb = mem.callbacks();

    const auto jp_boot = make_boot_bin("GVFJ08", 0u, kGameCubeDvdMagic);
    const uint32_t sample_crc = compute_dol_crc32(jp_boot.data(), jp_boot.size());
    CHECK(pipe.boot_from_boot_bin(jp_boot.data(), jp_boot.size(), 0u, kGvfj08Rev0ExpectedTextSpan, sample_crc, &cb, err));
    CHECK(err.empty());
    CHECK(pipe.stage() == BootPipelineStage::Ready);
    CHECK(pipe.status().is_booted);
    CHECK(!pipe.status().is_degraded);
    CHECK(pipe.region_profile().region_id == VjRegionId::JapanRevival_GVFJ08);
    CHECK(pipe.region_profile().allow_static_text_hooks);
    CHECK(pipe.region_profile().supports_sweet_mode);
    CHECK(pipe.vi_timing().vi_tv_format == 0u);
    CHECK(pipe.vi_timing().vi_lines_per_frame == 525u);
    CHECK(pipe.vi_timing().xfb_height == 480u);

    // Verify Card 1 aspect patch constants applied to both 0x801F6880 and 0x8020DD18
    CHECK(pipe.card_patch_report().card1_aspect_patched_count == 2u);
    CHECK(pipe.card_patch_report().card1_entries[0].vaddr == 0x801F6880u);
    CHECK(pipe.card_patch_report().card1_entries[1].vaddr == 0x8020DD18u);
    CHECK(pipe.card_patch_report().card1_entries[0].applied);
    CHECK(pipe.card_patch_report().card1_entries[1].applied);
    CHECK(approx_eq(mem.floats[0x801F6880u], 16.0f / 9.0f));
    CHECK(approx_eq(mem.floats[0x8020DD18u], 16.0f / 9.0f));
    CHECK(pipe.card_patch_report().card1_cinesco_hook_enabled);
    CHECK(pipe.card_patch_report().card2_font_hook_enabled);
    CHECK(pipe.card_patch_report().card3_audio_ax_verified);
    CHECK(pipe.card_patch_report().card3_dsp_subframe_samples == 160u);
    CHECK(pipe.card_patch_report().card4_iso_bounds_verified);
    CHECK(pipe.card_patch_report().card4_pad_hook_enabled);

    // Switch to Ultrawide 21:9 via ngc::AspectRatioMode and re-patch
    pipe.set_aspect_mode(ngc::AspectRatioMode::Ultrawide_21_9);
    CHECK(pipe.apply_card1_aspect_patch(cb) == 2u);
    CHECK(approx_eq(mem.floats[0x801F6880u], 21.0f / 9.0f));
    CHECK(approx_eq(mem.floats[0x8020DD18u], 21.0f / 9.0f));
    CHECK(pipe.status().render_width == 1120u * 6u);

    // 4. GVFJ08 Rev 1 degradation (must disable static text hooks & skip Card 1 write)
    mem.floats[0x801F6880u] = 4.0f / 3.0f;
    mem.floats[0x8020DD18u] = 4.0f / 3.0f;
    const auto jp_rev1 = make_boot_bin("GVFJ08", 1u, kGameCubeDvdMagic);
    CHECK(pipe.boot_from_boot_bin(jp_rev1.data(), jp_rev1.size(), 0u, kGvfj08Rev0ExpectedTextSpan, 0u, &cb, err));
    CHECK(pipe.status().is_degraded);
    CHECK(!pipe.region_profile().allow_static_text_hooks);
    CHECK(pipe.card_patch_report().card1_aspect_patched_count == 0u);
    CHECK(approx_eq(mem.floats[0x801F6880u], 4.0f / 3.0f));
    CHECK(!pipe.card_patch_report().card1_cinesco_hook_enabled);
    CHECK(!pipe.card_patch_report().card2_font_hook_enabled);
    CHECK(!pipe.card_patch_report().card4_pad_hook_enabled);

    // 5. NTSC-U (GVFE08) safe degradation
    const auto us_boot = make_boot_bin("GVFE08", 0u, kGameCubeDvdMagic);
    CHECK(pipe.boot_from_boot_bin(us_boot.data(), us_boot.size(), 1u, 0x1F0000u, 0u, &cb, err));
    CHECK(pipe.region_profile().region_id == VjRegionId::Usa_GVFE08);
    CHECK(pipe.status().is_degraded);
    CHECK(!pipe.region_profile().allow_static_text_hooks);
    CHECK(pipe.vi_timing().vi_tv_format == 0u);
    CHECK(!pipe.switch_pal_frequency(false)); // NTSC-U cannot switch to PAL50

    // 6. PAL (GVFP08) PAL60 -> PAL50 switching
    const auto pal_boot = make_boot_bin("GVFP08", 0u, kGameCubeDvdMagic);
    CHECK(pipe.boot_from_boot_bin(pal_boot.data(), pal_boot.size(), 2u, 0x1F0000u, 0u, &cb, err));
    CHECK(pipe.region_profile().region_id == VjRegionId::Europe_GVFP08);
    CHECK(pipe.vi_timing().standard == VideoStandard::Pal60);
    CHECK(pipe.vi_timing().vi_tv_format == 5u);
    CHECK(pipe.vi_timing().xfb_height == 480u);

    CHECK(pipe.switch_pal_frequency(false));
    CHECK(pipe.vi_timing().standard == VideoStandard::Pal50);
    CHECK(pipe.vi_timing().vi_tv_format == 1u);
    CHECK(pipe.vi_timing().vi_lines_per_frame == 625u);
    CHECK(pipe.vi_timing().xfb_height == 528u);
    CHECK(pipe.vi_timing().frame_duration_us == 20000u);
    CHECK(approx_eq(static_cast<float>(pipe.vi_timing().audio_subframes_per_vi), 4.0f));

    // 7. Shutdown and reset verification
    pipe.shutdown_and_reset();
    CHECK(pipe.stage() == BootPipelineStage::Unmounted);
    CHECK(!pipe.status().is_booted);
    CHECK(pipe.status().game_id.empty());
    CHECK(pipe.card_patch_report().card1_aspect_patched_count == 0u);
    CHECK(pipe.reset_count() == 1u);

    std::cout << "test_prod_runtime_boot_pipeline: " << g_assertions
              << " assertions, " << g_failures << " failures.\n";
    return (g_failures == 0 && g_assertions >= 30) ? 0 : 1;
}
