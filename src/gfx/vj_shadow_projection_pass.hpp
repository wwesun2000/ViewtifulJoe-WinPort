#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Widescreen Projected Shadow & Spotlight Matrix
// Parity Guard (C_MTXLightPerspective 4:3 -> 16:9 -> 21:9 UV Invariance)
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct ShadowProj* identifiers to coexist cleanly with
// vj_widescreen_scissor_guard.hpp and vj_host_common.hpp.
// ============================================================================

#include <array>
#include <cstdint>

namespace vj::gfx {

inline constexpr float kShadowProjBaseAspect4x3  = 4.0f / 3.0f;
inline constexpr float kShadowProjAspect16x9     = 16.0f / 9.0f;
inline constexpr float kShadowProjAspect21x9     = 21.0f / 9.0f;

enum class ShadowProjKind : uint8_t {
    WorldCharacterShadow = 0u, // Must remain invariant under widescreen camera expansion
    WorldSpotlight       = 1u, // Must remain invariant under widescreen camera expansion
    ScreenSpaceOverlay   = 2u  // Scales with viewport aspect
};

struct ShadowProjFrustum {
    float          fovy_deg       = 45.0f;
    float          base_aspect    = kShadowProjBaseAspect4x3;
    float          scale_s        = 0.5f;
    float          scale_t        = -0.5f;
    float          trans_s        = 0.5f;
    float          trans_t        = 0.5f;
    ShadowProjKind kind           = ShadowProjKind::WorldCharacterShadow;
};

struct ShadowProjMtx3x4 {
    std::array<float, 12u> m{}; // Row-major 3x4 (Dolphin Mtx34)
};

struct ShadowProjUvSample {
    float u     = 0.0f;
    float v     = 0.0f;
    bool  valid = false;
};

struct ShadowProjParityStats {
    uint64_t matrices_built       = 0ull;
    uint64_t matrices_compensated = 0ull;
    uint64_t screen_space_passed  = 0ull;
    uint64_t rejected_degenerate  = 0ull;
};

class VjShadowProjectionPass {
public:
    VjShadowProjectionPass() noexcept = default;

    void reset() noexcept;

    // Builds canonical Dolphin C_MTXLightPerspective(fovy, aspect, scaleS, scaleT, transS, transT).
    [[nodiscard]] ShadowProjMtx3x4 build_light_perspective(
        const ShadowProjFrustum& frustum,
        float camera_aspect
    ) noexcept;

    // Compensates an already-widened light-projection matrix back to base_aspect parity
    // when kind is WorldCharacterShadow or WorldSpotlight.
    [[nodiscard]] ShadowProjMtx3x4 guard_widened_matrix(
        const ShadowProjMtx3x4& widened_mtx,
        ShadowProjKind kind,
        float base_aspect,
        float target_aspect
    ) noexcept;

    // Projects a light-space point (x, y, z) where z < 0 into projective texture UV (u, v).
    [[nodiscard]] static ShadowProjUvSample project_point_uv(
        const ShadowProjMtx3x4& mtx,
        float x,
        float y,
        float z
    ) noexcept;

    // Returns true if two projected UV samples match within epsilon.
    [[nodiscard]] static bool uv_within_parity(
        const ShadowProjUvSample& a,
        const ShadowProjUvSample& b,
        float epsilon = 1e-4f
    ) noexcept;

    [[nodiscard]] ShadowProjParityStats stats() const noexcept { return stats_; }

private:
    static bool is_valid_aspect(float aspect) noexcept;

    ShadowProjParityStats stats_{};
};

} // namespace vj::gfx
