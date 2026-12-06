#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Dolphin SDK mtx.o / vec.o C++20 Lift &
// Big-Endian BeMtx34 / BeMtx44 MEM1 Bridge
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct SdkMath* identifiers to coexist cleanly with
// vj_decomp_math_mtx.hpp, vj_decomp_gx_matrix_hooks.hpp, and vj_decomp_abi_types.hpp.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vj::decompiled {

inline constexpr size_t kSdkMathMtx34Bytes = 48u; // 3 x 4 x 4 bytes
inline constexpr size_t kSdkMathMtx44Bytes = 64u; // 4 x 4 x 4 bytes

struct SdkMathVec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct SdkMathMtx34 {
    std::array<std::array<float, 4u>, 3u> m{};

    [[nodiscard]] static SdkMathMtx34 identity() noexcept;
};

struct SdkMathMtx44 {
    std::array<std::array<float, 4u>, 4u> m{};

    [[nodiscard]] static SdkMathMtx44 identity() noexcept;
};

class VjDecompSdkMathBridge {
public:
    // ---- Dolphin SDK mtx.o Equivalents ----
    [[nodiscard]] static SdkMathMtx44 c_mtx_perspective(
        float fovy_deg,
        float aspect,
        float z_near,
        float z_far
    ) noexcept;

    [[nodiscard]] static SdkMathMtx34 c_mtx_light_perspective(
        float fovy_deg,
        float aspect,
        float scale_s,
        float scale_t,
        float trans_s,
        float trans_t
    ) noexcept;

    [[nodiscard]] static SdkMathMtx44 c_mtx_ortho(
        float top,
        float bottom,
        float left,
        float right,
        float z_near,
        float z_far
    ) noexcept;

    [[nodiscard]] static SdkMathMtx34 c_mtx_look_at(
        const SdkMathVec3& cam_pos,
        const SdkMathVec3& cam_up,
        const SdkMathVec3& target
    ) noexcept;

    [[nodiscard]] static SdkMathMtx34 ps_mtx_concat(
        const SdkMathMtx34& a,
        const SdkMathMtx34& b
    ) noexcept;

    [[nodiscard]] static bool ps_mtx_inverse(
        const SdkMathMtx34& src,
        SdkMathMtx34& out_inv
    ) noexcept;

    // ---- Dolphin SDK vec.o Equivalents ----
    [[nodiscard]] static SdkMathVec3 ps_vec_add(const SdkMathVec3& a, const SdkMathVec3& b) noexcept;
    [[nodiscard]] static SdkMathVec3 ps_vec_subtract(const SdkMathVec3& a, const SdkMathVec3& b) noexcept;
    [[nodiscard]] static SdkMathVec3 ps_vec_scale(const SdkMathVec3& src, float scale) noexcept;
    [[nodiscard]] static SdkMathVec3 ps_vec_normalize(const SdkMathVec3& src) noexcept;
    [[nodiscard]] static float ps_vec_dot_product(const SdkMathVec3& a, const SdkMathVec3& b) noexcept;
    [[nodiscard]] static SdkMathVec3 ps_vec_cross_product(const SdkMathVec3& a, const SdkMathVec3& b) noexcept;

    // ---- Big-Endian MEM1 BeMtx34 / BeMtx44 Serialization Helpers ----
    static bool write_be_mtx34(std::span<uint8_t> mem, size_t offset, const SdkMathMtx34& mtx) noexcept;
    static bool read_be_mtx34(std::span<const uint8_t> mem, size_t offset, SdkMathMtx34& out) noexcept;
    static bool write_be_mtx44(std::span<uint8_t> mem, size_t offset, const SdkMathMtx44& mtx) noexcept;
    static bool read_be_mtx44(std::span<const uint8_t> mem, size_t offset, SdkMathMtx44& out) noexcept;
};

} // namespace vj::decompiled
