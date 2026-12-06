#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace vj::decompiled {

// Verified GVFJ08 Rev 0 anchors strictly from re_data/re_anchors_phase4_gameplay.json
inline constexpr uint32_t kVjV7AddrCMtxPerspective    = 0x80003E6Cu;
inline constexpr uint32_t kVjV7AddrGxFrameBegin       = 0x800E272Cu;
inline constexpr uint32_t kVjV7AddrSceneRenderCommit  = 0x800E28E8u;
inline constexpr uint32_t kVjV7AddrViewportDisplay    = 0x800E24ACu;

inline constexpr size_t kVjV7GxMaxPosMtxSlots         = 10u;
inline constexpr size_t kVjV7XfMaxLights              = 8u;

using VjV7Mtx44 = std::array<std::array<float, 4>, 4>;
using VjV7Mtx34 = std::array<std::array<float, 4>, 3>;
using VjV7Vec3  = std::array<float, 3>;

struct VjV7XfLight {
    bool enabled = false;
    VjV7Vec3 dir{0.0f, 0.0f, 1.0f};
    float intensity = 1.0f;
};

struct VjV7ToonRampCoords {
    float diffuse_sum = 0.0f;
    float srtg_u = 0.0f;
    float srtg_v = 0.5f;
};

struct VjV7GxMtxLightingState {
    std::array<VjV7Mtx34, kVjV7GxMaxPosMtxSlots> pos_mtx_slots{};
    VjV7Mtx44 active_proj_mtx{};
    std::array<VjV7XfLight, kVjV7XfMaxLights> xf_lights{};
};

void vj_v7_mtx_perspective(VjV7Mtx44& out_mtx, float fovy_deg, float aspect, float z_near, float z_far) noexcept;
void vj_v7_mtx_ortho(VjV7Mtx44& out_mtx, float top, float bottom, float left, float right, float z_near, float z_far) noexcept;
void vj_v7_mtx_concat(const VjV7Mtx34& a, const VjV7Mtx34& b, VjV7Mtx34& out_ab) noexcept;
[[nodiscard]] bool vj_v7_mtx_inverse(const VjV7Mtx34& src, VjV7Mtx34& out_inv) noexcept;
[[nodiscard]] bool vj_v7_gx_load_pos_mtx_imm(VjV7GxMtxLightingState& st, const VjV7Mtx34& mtx, uint32_t slot_idx) noexcept;
[[nodiscard]] VjV7ToonRampCoords vj_v7_xf_compute_toon_ramp_srtg(
    const std::array<VjV7XfLight, kVjV7XfMaxLights>& lights,
    const VjV7Vec3& world_normal,
    float ambient = 0.0f,
    float ramp_v = 0.5f
) noexcept;

} // namespace vj::decompiled
