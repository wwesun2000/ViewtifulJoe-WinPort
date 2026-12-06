#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room GameCube Dolphin MTX/VEC/QUAT &
// Paired-Singles Math Library with Widescreen Aspect Scaler
// Matches Flipper GX clip-space depth convention (z=-near -> -1, z=-far -> 0).
// Standalone C++20, zero <windows.h> dependency.
// ============================================================================

#include <array>
#include <cstdint>

namespace vj::decompiled {

inline constexpr float kPi           = 3.14159265358979323846f;
inline constexpr float kDegToRad     = kPi / 180.0f;
inline constexpr float kAspect4x3    = 4.0f / 3.0f;
inline constexpr float kAspect16x9   = 16.0f / 9.0f;
inline constexpr float kAspect21x9   = 21.0f / 9.0f;

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct Vec4 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 1.0f;
};

struct Quat {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 1.0f;
};

using Mtx34 = std::array<std::array<float, 4>, 3>;
using Mtx44 = std::array<std::array<float, 4>, 4>;

// ============================================================================
// Vector (PSVEC) Operations
// ============================================================================

[[nodiscard]] Vec3 PSVECAdd(const Vec3& a, const Vec3& b) noexcept;
[[nodiscard]] Vec3 PSVECSubtract(const Vec3& a, const Vec3& b) noexcept;
[[nodiscard]] Vec3 PSVECScale(const Vec3& src, float scale) noexcept;
[[nodiscard]] float PSVECDotProduct(const Vec3& a, const Vec3& b) noexcept;
[[nodiscard]] Vec3 PSVECCrossProduct(const Vec3& a, const Vec3& b) noexcept;
[[nodiscard]] float PSVECSquareMag(const Vec3& v) noexcept;
[[nodiscard]] float PSVECMag(const Vec3& v) noexcept;
[[nodiscard]] Vec3 PSVECNormalize(const Vec3& src) noexcept;

// ============================================================================
// 3x4 Affine Matrix (PSMTX / C_MTX) Operations
// ============================================================================

void PSMTXIdentity(Mtx34& m) noexcept;
void PSMTXCopy(const Mtx34& src, Mtx34& dst) noexcept;
void PSMTXConcat(const Mtx34& a, const Mtx34& b, Mtx34& ab) noexcept;

// Computes affine 3x4 inverse; returns 1 on success, 0 if singular (matching Dolphin SDK).
[[nodiscard]] uint32_t PSMTXInverse(const Mtx34& src, Mtx34& inv) noexcept;

void PSMTXTrans(Mtx34& m, float tx, float ty, float tz) noexcept;
void PSMTXScale(Mtx34& m, float sx, float sy, float sz) noexcept;
void PSMTXRotRad(Mtx34& m, char axis, float rad) noexcept;
void PSMTXQuat(Mtx34& m, const Quat& q) noexcept;

[[nodiscard]] Vec3 PSMTXMultVec(const Mtx34& m, const Vec3& src) noexcept;

// Right-handed camera view matrix (camera looks along -Z in view space)
void C_MTXLookAt(Mtx34& m, const Vec3& cam_pos, const Vec3& cam_up, const Vec3& target) noexcept;

// ============================================================================
// 4x4 Projection Matrix (C_MTXPerspective / C_MTXOrtho) & Widescreen Scaler
// ============================================================================

// Flipper GX perspective projection: right-handed view space, z=-near_z -> -1.0, z=-far_z -> 0.0.
void C_MTXPerspective(
    Mtx44& m,
    float fov_y_deg,
    float aspect,
    float near_z,
    float far_z
) noexcept;

// Flipper GX orthographic projection: z=-near_z -> -1.0, z=-far_z -> 0.0.
void C_MTXOrtho(
    Mtx44& m,
    float top,
    float bottom,
    float left,
    float right,
    float near_z,
    float far_z
) noexcept;

// Transforms a view-space point by a 4x4 projection matrix into clip space.
[[nodiscard]] Vec4 MTX44MultVec3(const Mtx44& m, const Vec3& v) noexcept;

// Returns true if m matches a perspective projection signature (m[3][2] != 0 && m[3][3] == 0).
[[nodiscard]] bool is_perspective_mtx44(const Mtx44& m) noexcept;

// Widens a 4:3 (or base_aspect) perspective projection matrix to target_aspect while
// preserving vertical FOV and GX depth invariants. Returns false if matrix is not perspective.
bool widen_perspective_43_to_aspect(
    Mtx44& m,
    float target_aspect,
    float base_aspect = kAspect4x3
) noexcept;

// ============================================================================
// Quaternion (C_QUAT) Operations
// ============================================================================

[[nodiscard]] Quat C_QUATNormalize(const Quat& q) noexcept;
[[nodiscard]] Quat C_QUATMultiply(const Quat& p, const Quat& q) noexcept;
[[nodiscard]] Quat C_QUATSlerp(const Quat& p, const Quat& q, float t) noexcept;

} // namespace vj::decompiled
