#include "../../src/l10n/vj_v7_live_subtitle_engine.hpp"

#include <cassert>
#include <iostream>
#include <string>

int main() {
    using namespace vj::l10n;

    // 1. Kinsoku check: leading punctuation must never start a wrapped line
    const std::string sample_cjk = "\xE8\x93\x9D\xE9\x98\x9F\xE9\x95\xBF\xE8\xAF\xB4\xE5\xBF\xAB\xE4\xBD\xBF\xE7\x94\xA8\xE6\x85\xA2\xE5\x8A\xA8\xE4\xBD\x9C\xE3\x80\x82<04>\xE5\x8F\x98\xE8\xBA\xAB\xEF\xBC\x81";
    const auto pages = VjV7LiveSubtitleEngine::split_pages(sample_cjk);
    assert(pages.size() == 2u);

    const auto lines = VjV7LiveSubtitleEngine::wrap_kinsoku_lines(pages[0], 10u);
    assert(lines.size() >= 2u);
    for (const auto& ln : lines) {
        assert(ln.rfind("\xE3\x80\x82", 0u) != 0u); // Never starts with 。
        assert(ln.rfind("\xE3\x80\x81", 0u) != 0u); // Never starts with 、
    }

    // 2. Dual-backend 16:9 & 21:9 parity and zero center-screen overlap
    VjV7LiveSubtitleEngine engine{};
    VjV3LiveTelemetrySample vk_tel{};
    vk_tel.frame_counter = 100ull;
    vk_tel.vfx_active_bitmask = kVjV3MaskForestLive;
    vk_tel.vwatch_just_acquired = true;
    vk_tel.aspect_mode = VjV3AspectMode::Ultrawide21x9;
    vk_tel.backend = VjV3RenderBackendId::Vulkan13;

    auto d3d_tel = vk_tel;
    d3d_tel.backend = VjV3RenderBackendId::Direct3D11;

    const auto vk_out = engine.build_frame_commands(vk_tel, sample_cjk, 1u, 16u);
    const auto d3d_out = engine.build_frame_commands(d3d_tel, sample_cjk, 1u, 16u);

    assert(vk_out.zero_center_overlap);
    assert(!vk_out.draw_commands.empty());
    assert(vk_out.draw_commands[0].current_page_index == 1u);
    assert(vk_out.draw_commands[0].total_pages == 2u);
    assert(VjV7LiveSubtitleEngine::verify_dual_backend_parity(vk_out, d3d_out));

    std::cout << "[PASS] test_v7_live_subtitle_engine\n";
    return 0;
}
