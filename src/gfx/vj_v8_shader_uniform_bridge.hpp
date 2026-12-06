#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace vj {

// Strictly zero <windows.h> in header.
// Strictly zero embedded alignas(16) members inside structs -> zero MSVC C4324 padding warnings.

inline constexpr size_t kVjV8UniformVec4Count = 16u; // 16 x vec4 = 64 floats = 256 bytes
inline constexpr size_t kVjV8UniformFloatCount = kVjV8UniformVec4Count * 4u;
inline constexpr size_t kVjV8UniformBufferBytes = kVjV8UniformFloatCount * sizeof(float);

enum class VjV8ShaderBackend : uint8_t {
    D3D11Hlsl = 0u,
    Vulkan13Spirv = 1u
};

enum class VjV8AspectPreset : uint8_t {
    Native4x3 = 0u,
    Widescreen16x9 = 1u,
    Ultrawide21x9 = 2u
};

struct VjV8ActiveVfxParams {
    uint32_t vfx_bitmask = 0u;
    float slow_weight = 0.0f;
    float mach_weight = 0.0f;
    float zoom_weight = 0.0f;
    float film_grain_intensity = 0.0f;
    float film_grain_seed = 0.0f;
    float letterbox_bar_ratio = 0.0f;
    float time_sec = 0.0f;
    float sepia_amount = 0.0f;
    float warmth_boost = 0.0f;
    float saturation_scale = 1.0f;
    float pad_vfx = 0.0f;
};

struct VjV8CameraHorPlusParams {
    std::array<float, 16> proj_mtx{};
    std::array<float, 16> view_mtx{};
    float fovy_deg = 50.0f;
    float native_aspect = 4.0f / 3.0f;
    float target_aspect = 16.0f / 9.0f;
    float hor_plus_scale = 1.3333334f;
};

struct VjV8ToonRampParams {
    float srtg_u_bias = 0.0f;
    float srtg_v_coord = 0.5f;
    float cel_band_low = 0.35f;
    float cel_band_high = 0.72f;
    std::array<float, 3> rim_light_dir{0.0f, 0.70710678f, 0.70710678f};
    float rim_intensity = 0.25f;
    std::array<float, 4> outline_rgba{0.05f, 0.05f, 0.07f, 1.0f};
};

struct VjV8UniformFramePacket {
    VjV8ActiveVfxParams vfx{};
    VjV8CameraHorPlusParams camera{};
    VjV8ToonRampParams toon{};
};

struct VjV8PackedUniformBuffer {
    VjV8ShaderBackend backend = VjV8ShaderBackend::Vulkan13Spirv;
    std::array<uint8_t, kVjV8UniformBufferBytes> bytes{};
    uint32_t fnv1a_hash = 0u;
};

struct VjV8UniformFieldLayout {
    const char* field_name = "";
    size_t offset_bytes = 0u;
    size_t size_bytes = 0u;
    size_t vec4_register = 0u;
};

struct VjV8UniformParityReport {
    bool bit_exact_match = false;
    bool alignment_16b_valid = false;
    uint32_t d3d11_hash = 0u;
    uint32_t vulkan_hash = 0u;
    size_t mismatch_count = 0u;
    size_t first_mismatch_byte = 0u;
    float max_float_abs_diff = 0.0f;
    std::string summary;
};

struct VjV8ViewportBoundsReport {
    bool valid = false;
    bool rule3_hud_preserved = false;
    bool zero_pillar_seams = false;
    float target_aspect = 4.0f / 3.0f;
    float hor_plus_scale = 1.0f;
    float ortho_left = 0.0f;
    float ortho_right = 640.0f;
    float hud_x = 0.0f;
    float hud_y = 0.0f;
    float hud_w = 640.0f;
    float hud_h = 480.0f;
    float letterbox_top_px = 0.0f;
    float letterbox_bottom_px = 0.0f;
};

class VjV8ShaderUniformBridge {
public:
    VjV8ShaderUniformBridge() noexcept = default;

    // Builds an identity 4x4 matrix and standard Hor+ perspective projection matrix.
    [[nodiscard]] static std::array<float, 16> make_identity_mtx44() noexcept;
    [[nodiscard]] static std::array<float, 16> make_hor_plus_perspective_mtx44(
        float fovy_deg,
        float target_aspect,
        float z_near,
        float z_far
    ) noexcept;

    // Packs packet into flat 256-byte std140 (Vulkan) or cbuffer (D3D11) layout.
    [[nodiscard]] static VjV8PackedUniformBuffer pack_uniforms(
        const VjV8UniformFramePacket& packet,
        VjV8ShaderBackend backend
    ) noexcept;

    // Verifies bit-level parity between D3D11 HLSL cbuffer and Vulkan 1.3 SPIR-V std140 UBO.
    [[nodiscard]] static VjV8UniformParityReport verify_backend_parity(
        const VjV8PackedUniformBuffer& d3d11_buf,
        const VjV8PackedUniformBuffer& vulkan_buf
    );

    // Returns canonical 16-byte register table for both backends.
    [[nodiscard]] static const std::array<VjV8UniformFieldLayout, 16>& layout_table() noexcept;

    // Validates 4:3 / 16:9 / 21:9 letterbox/pillarbox bounds & Rule 3 2D HUD separation.
    [[nodiscard]] static VjV8ViewportBoundsReport validate_viewport_bounds(
        uint32_t render_width,
        uint32_t render_height,
        VjV8AspectPreset preset,
        float letterbox_bar_ratio
    ) noexcept;

private:
    static void write_f32_le(std::array<uint8_t, kVjV8UniformBufferBytes>& dst, size_t float_index, float value) noexcept;
    static float read_f32_le(const std::array<uint8_t, kVjV8UniformBufferBytes>& src, size_t float_index) noexcept;
    static uint32_t compute_fnv1a(const std::array<uint8_t, kVjV8UniformBufferBytes>& data) noexcept;
};

} // namespace vj
