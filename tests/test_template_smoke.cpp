#include "ngc_config_path.hpp"
#include "ngc_game_adapter.hpp"
#include "ngc_logger.hpp"
#include "ngc_vulkan_shaders.hpp"

#include <cmath>
#include <cstdio>
#include <filesystem>

static bool near_f(float a, float b, float eps = 0.01f) {
    return std::fabs(a - b) <= eps;
}

int main() {
    using namespace ngc;

    const auto o43 = compute_symmetric_ortho_bounds(AspectRatioMode::Original_4_3);
    if (!near_f(o43.left, 0.0f) || !near_f(o43.right, 640.0f)) {
        std::fprintf(stderr, "FAIL: 4:3 bounds mismatch\n");
        return 1;
    }

    const auto o169 = compute_symmetric_ortho_bounds(AspectRatioMode::Widescreen_16_9);
    if (!near_f(o169.left, -106.6667f) || !near_f(o169.right, 746.6667f)) {
        std::fprintf(stderr, "FAIL: 16:9 bounds mismatch: %.4f .. %.4f\n", o169.left, o169.right);
        return 1;
    }

    const auto o219 = compute_symmetric_ortho_bounds(AspectRatioMode::Ultrawide_21_9);
    if (!near_f(o219.left, -240.0f) || !near_f(o219.right, 880.0f)) {
        std::fprintf(stderr, "FAIL: 21:9 bounds mismatch: %.4f .. %.4f\n", o219.left, o219.right);
        return 1;
    }

    static_assert(sizeof(vk_shaders::kGxTevVertSpv) > 64u, "SPIR-V blobs must be populated");

    Logger logger;
    LogConfig lc{};
    lc.log_dir = (std::filesystem::temp_directory_path() / "ngc_template_smoke_logs").string();
    lc.base_name = "template_smoke";
    if (!logger.init(lc)) {
        std::fprintf(stderr, "FAIL: logger init failed\n");
        return 1;
    }
    logger.log(LogLevel::Info, "SMOKE", "ngc-winport-template C++20 smoke OK");
    logger.shutdown();
    std::filesystem::remove_all(lc.log_dir);

    if (normalize_config_json_path("Z:\\home\\deck\\game.iso") != "Z:/home/deck/game.iso") {  // ngc-audit: allow-drive-path
        std::fprintf(stderr, "FAIL: config path normalization mismatch\n");
        return 1;
    }
    const auto cfg_dir = std::filesystem::temp_directory_path() / "ngc_template_smoke_cfg";
    std::filesystem::remove_all(cfg_dir);
    const std::string nested_cfg = (cfg_dir / "nested" / "settings.json").string();
    if (!ensure_config_parent_dir(nested_cfg) || !std::filesystem::is_directory(cfg_dir / "nested")) {
        std::fprintf(stderr, "FAIL: ensure_config_parent_dir failed\n");
        return 1;
    }
    if (resolve_config_path("").empty()) {
        std::fprintf(stderr, "FAIL: resolve_config_path returned empty\n");
        return 1;
    }
    std::filesystem::remove_all(cfg_dir);

    std::printf("PASS: ngc-winport-template smoke tests passed\n");
    return 0;
}
