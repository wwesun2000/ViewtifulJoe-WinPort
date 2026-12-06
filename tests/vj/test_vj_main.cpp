#include "ngc_config_path.hpp"
#include "ngc_game_adapter.hpp"
#include "ngc_logger.hpp"
#include "ngc_vulkan_shaders.hpp"
#include "vj_game_adapter.hpp"

#include <cmath>
#include <cstdio>
#include <filesystem>

namespace {

bool near_f(float a, float b, float eps = 0.01f) {
    return std::fabs(a - b) <= eps;
}

}  // namespace

int main() {
    using namespace ngc;

    const auto ortho_43 = compute_symmetric_ortho_bounds(AspectRatioMode::Original_4_3);
    if (!near_f(ortho_43.left, 0.0f) || !near_f(ortho_43.right, 640.0f)) {
        std::fprintf(stderr, "FAIL: 4:3 ortho bounds mismatch\n");
        return 1;
    }

    const auto ortho_169 = compute_symmetric_ortho_bounds(AspectRatioMode::Widescreen_16_9);
    if (!near_f(ortho_169.left, -106.6667f) || !near_f(ortho_169.right, 746.6667f)) {
        std::fprintf(stderr, "FAIL: 16:9 ortho bounds mismatch\n");
        return 1;
    }

    const auto ortho_219 = compute_symmetric_ortho_bounds(AspectRatioMode::Ultrawide_21_9);
    if (!near_f(ortho_219.left, -240.0f) || !near_f(ortho_219.right, 880.0f)) {
        std::fprintf(stderr, "FAIL: 21:9 ortho bounds mismatch\n");
        return 1;
    }

    static_assert(sizeof(vk_shaders::kGxTevVertSpv) > 64u, "SPIR-V vertex blob must be populated");
    static_assert(sizeof(vk_shaders::kGxTevFragSpv) > 64u, "SPIR-V fragment blob must be populated");

    Logger logger;
    LogConfig lc{};
    lc.log_dir = (std::filesystem::temp_directory_path() / "vj_tests_logs").string();
    lc.base_name = "vj_tests";
    if (!logger.init(lc)) {
        std::fprintf(stderr, "FAIL: logger init failed\n");
        return 1;
    }
    logger.log(LogLevel::Info, "VJ_TESTS", "C++20 baseline verification passed");
    logger.shutdown();
    std::filesystem::remove_all(lc.log_dir);

    if (normalize_config_json_path("Z:\\games\\vj.iso") != "Z:/games/vj.iso") {  // ngc-audit: allow-drive-path
        std::fprintf(stderr, "FAIL: normalize_config_json_path mismatch\n");
        return 1;
    }

    const auto adapter = vj::make_gvfj08_adapter();
    if (adapter.iso_and_input.game_id != "GVFJ08" ||
        adapter.iso_and_input.text_section_start != 0x80003100u ||
        adapter.iso_and_input.text_section_end != 0x801F6760u ||
        adapter.audio.driver_kind != ngc::AudioDriverKind::Dolphin_AX ||
        adapter.audio.dsp_subframe_samples != 160u ||
        !adapter.audio.immediate_end_wrap) {
        std::fprintf(stderr, "FAIL: vj::make_gvfj08_adapter mismatch\n");
        return 1;
    }

    const auto anchors = vj::make_gvfj08_sdk_anchors();
    auto in_text = [](uint32_t addr) {
        return addr >= 0x80003100u && addr < 0x801F6760u && (addr & 3u) == 0u;
    };
    if (anchors.dol_entry != 0x80003100u ||
        !in_text(anchors.os_init) ||
        !in_text(anchors.vi_init) ||
        !in_text(anchors.gx_init) ||
        !in_text(anchors.ax_init) ||
        !in_text(anchors.c_mtx_perspective) ||
        !in_text(anchors.c_mtx_ortho)) {
        std::fprintf(stderr, "FAIL: vj::make_gvfj08_sdk_anchors out of .text bounds\n");
        return 1;
    }

    std::printf("PASS: vj_tests C++20 verification passed\n");
    return 0;
}
