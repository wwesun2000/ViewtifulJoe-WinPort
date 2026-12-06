#include "../../src/gfx/vj_v8_shader_uniform_bridge.hpp"

#include <cassert>
#include <cmath>
#include <iostream>

int main() {
    using namespace vj;

    static_assert(kVjV8UniformBufferBytes == 256u, "UBO must be exact 256 bytes");
    static_assert(kVjV8UniformBufferBytes % 16u == 0u, "UBO must be 16-byte aligned");

    VjV8UniformFramePacket pkt{};
    pkt.camera.proj_mtx = VjV8ShaderUniformBridge::make_hor_plus_perspective_mtx44(50.0f, 16.0f / 9.0f, 1.0f, 10000.0f);
    pkt.camera.view_mtx = VjV8ShaderUniformBridge::make_identity_mtx44();
    pkt.camera.fovy_deg = 50.0f;
    pkt.camera.native_aspect = 4.0f / 3.0f;
    pkt.camera.target_aspect = 16.0f / 9.0f;
    pkt.camera.hor_plus_scale = (16.0f / 9.0f) / (4.0f / 3.0f);

    pkt.vfx.vfx_bitmask = 0x00200305u;
    pkt.vfx.slow_weight = 1.0f;
    pkt.vfx.zoom_weight = 0.75f;
    pkt.vfx.film_grain_intensity = 0.18f;
    pkt.vfx.letterbox_bar_ratio = 0.11f;
    pkt.vfx.time_sec = 42.25f;

    pkt.toon.srtg_u_bias = 0.02f;
    pkt.toon.srtg_v_coord = 0.5f;
    pkt.toon.cel_band_low = 0.32f;
    pkt.toon.cel_band_high = 0.74f;

    const auto d3d_buf = VjV8ShaderUniformBridge::pack_uniforms(pkt, VjV8ShaderBackend::D3D11Hlsl);
    const auto vk_buf = VjV8ShaderUniformBridge::pack_uniforms(pkt, VjV8ShaderBackend::Vulkan13Spirv);
    const auto parity = VjV8ShaderUniformBridge::verify_backend_parity(d3d_buf, vk_buf);
    assert(parity.bit_exact_match);
    assert(parity.alignment_16b_valid);
    assert(parity.mismatch_count == 0u);
    assert(parity.d3d11_hash == parity.vulkan_hash);

    // Perturb 1 byte and ensure parity verifier catches mismatch
    auto vk_corrupt = vk_buf;
    vk_corrupt.bytes[144u] ^= 0xFFu;
    const auto bad_parity = VjV8ShaderUniformBridge::verify_backend_parity(d3d_buf, vk_corrupt);
    assert(!bad_parity.bit_exact_match);
    assert(bad_parity.mismatch_count == 1u);
    assert(bad_parity.first_mismatch_byte == 144u);

    // Validate 16:9 and 21:9 Rule 3 viewport/HUD bounds
    const auto vp16 = VjV8ShaderUniformBridge::validate_viewport_bounds(1920u, 1080u, VjV8AspectPreset::Widescreen16x9, 0.10f);
    assert(vp16.valid);
    assert(vp16.rule3_hud_preserved);
    assert(vp16.zero_pillar_seams);
    assert(std::fabs(vp16.hud_w - 1440.0f) < 1e-2f);
    assert(std::fabs(vp16.hud_x - 240.0f) < 1e-2f);

    const auto vp21 = VjV8ShaderUniformBridge::validate_viewport_bounds(2560u, 1080u, VjV8AspectPreset::Ultrawide21x9, 0.12f);
    assert(vp21.valid);
    assert(vp21.rule3_hud_preserved);
    assert(vp21.zero_pillar_seams);
    assert(vp21.ortho_left < -200.0f);
    assert(vp21.ortho_right > 840.0f);

    std::cout << "[PASS] test_v8_shader_uniform_bridge (all checks OK)\n";
    return 0;
}
