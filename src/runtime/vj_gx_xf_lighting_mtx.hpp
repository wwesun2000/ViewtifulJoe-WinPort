#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Flipper GX XF Transform Unit,
// 256x4 Matrix Memory, 8-Channel Hardware Light Rig & Normal Matrix Stack
// Standalone C++20; uses distinct GxXf* identifiers.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>

#include "gfx/vj_gx_types.hpp"
#include "runtime/vj_dolphin_gx_state.hpp"

namespace vj::runtime {

inline constexpr size_t kGxXfPosMtxRows = 256u;
inline constexpr size_t kGxXfNrmMtxRows = 96u;
inline constexpr size_t kGxXfLightCount = 8u;
inline constexpr size_t kGxXfChannelCount = 2u;

struct GxXfVec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct GxXfColor4f {
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
    float a = 1.0f;
};

struct GxXfTangentBasis {
    GxXfVec3 normal{};
    GxXfVec3 tangent{};
    GxXfVec3 binormal{};
};

enum class GxXfDiffuseFn : uint8_t {
    None = 0u,
    Signed = 1u,
    Clamp = 2u
};

enum class GxXfAttnFn : uint8_t {
    None = 0u,
    Spot = 1u,
    Specular = 2u
};

struct GxXfLight {
    GxXfColor4f color{1.0f, 1.0f, 1.0f, 1.0f};
    GxXfVec3 position{0.0f, 0.0f, 0.0f};
    GxXfVec3 direction{0.0f, 0.0f, -1.0f};
    float a0 = 1.0f;
    float a1 = 0.0f;
    float a2 = 0.0f;
    float k0 = 1.0f;
    float k1 = 0.0f;
    float k2 = 0.0f;
};

struct GxXfColorChannel {
    bool lighting_enabled = false;
    uint8_t light_mask = 0u;
    GxXfDiffuseFn diffuse_fn = GxXfDiffuseFn::Clamp;
    GxXfAttnFn attn_fn = GxXfAttnFn::Spot;
    GxXfColor4f ambient{0.0f, 0.0f, 0.0f, 1.0f};
    GxXfColor4f material{1.0f, 1.0f, 1.0f, 1.0f};
};

class VjGxXfLightingMtx {
public:
    VjGxXfLightingMtx() noexcept;

    void reset() noexcept;

    // ---- XF Position/Tex Matrix Memory (256 x 4 floats) ----
    bool write_pos_mtx_row(uint32_t row_idx, float x, float y, float z, float w) noexcept;
    bool load_pos_mtx_3x4(uint32_t base_row, const std::array<float, 12u>& m34) noexcept;
    [[nodiscard]] std::array<float, 4u> read_pos_mtx_row(uint32_t row_idx) const noexcept;

    // ---- XF Normal Matrix Memory (96 x 3 floats) ----
    bool write_nrm_mtx_row(uint32_t row_idx, float x, float y, float z) noexcept;
    bool load_nrm_mtx_3x3(uint32_t base_row, const std::array<float, 9u>& m33) noexcept;
    [[nodiscard]] std::array<float, 3u> read_nrm_mtx_row(uint32_t row_idx) const noexcept;

    // ---- 8-Channel Hardware Light Rig & Color Channels ----
    bool set_light(uint32_t light_idx, const GxXfLight& light) noexcept;
    [[nodiscard]] const GxXfLight& light(uint32_t light_idx) const noexcept;

    bool set_channel(uint32_t chan_idx, const GxXfColorChannel& chan) noexcept;
    [[nodiscard]] const GxXfColorChannel& channel(uint32_t chan_idx) const noexcept;

    // ---- Geometry & Lighting Evaluation ----
    [[nodiscard]] static GxXfVec3 normalize_vec3(GxXfVec3 v) noexcept;
    [[nodiscard]] static float dot_vec3(GxXfVec3 a, GxXfVec3 b) noexcept;

    [[nodiscard]] GxXfVec3 transform_position(uint32_t base_row, GxXfVec3 pos) const noexcept;
    [[nodiscard]] GxXfVec3 transform_normal(uint32_t base_row, GxXfVec3 nrm, bool normalize_out = true) const noexcept;
    [[nodiscard]] GxXfTangentBasis transform_tangent_basis(
        uint32_t base_row,
        GxXfVec3 normal,
        GxXfVec3 tangent,
        GxXfVec3 binormal,
        bool normalize_out = true
    ) const noexcept;

    [[nodiscard]] GxXfColor4f evaluate_channel_color(
        uint32_t chan_idx,
        GxXfVec3 view_pos,
        GxXfVec3 view_normal
    ) const noexcept;

private:
    std::array<std::array<float, 4u>, kGxXfPosMtxRows> pos_mtx_{};
    std::array<std::array<float, 3u>, kGxXfNrmMtxRows> nrm_mtx_{};
    std::array<GxXfLight, kGxXfLightCount> lights_{};
    std::array<GxXfColorChannel, kGxXfChannelCount> channels_{};
};

} // namespace vj::runtime
