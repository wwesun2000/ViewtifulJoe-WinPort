#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <unordered_map>

namespace vj {

// Native x64 C++20 accelerated Dolphin SDK MTX/VEC/QUAT math (VjV11).
// Operates directly on big-endian MEM1 float32 buffers with aliasing and NaN/zero-vector safety.

enum class VjV11HotMathOp : uint8_t {
    None = 0u,
    MtxConcat = 1u,
    MtxMultVec = 2u,
    MtxInverse = 3u,
    MtxTranspose = 4u,
    MtxLookAt = 5u,
    MtxPerspective = 6u,
    VecNormalize = 7u,
    VecCrossProduct = 8u,
    QuatMtx = 9u,
    QuatSlerp = 10u
};

class VjV11HotMathEntryTable {
public:
    static constexpr uint32_t kMem1Base = 0x80000000u;
    static constexpr uint32_t kMem1Size = 0x01800000u;

    [[nodiscard]] bool register_entry(uint32_t entry_va, VjV11HotMathOp op);
    [[nodiscard]] VjV11HotMathOp lookup(uint32_t pc_va) const noexcept;
    [[nodiscard]] size_t size() const noexcept { return entries_.size(); }
    void clear() noexcept { entries_.clear(); }

private:
    std::unordered_map<uint32_t, VjV11HotMathOp> entries_;
};

// Big-endian float32 MEM1 helpers
[[nodiscard]] float vj_v11_read_be_f32(const uint8_t* ptr) noexcept;
void vj_v11_write_be_f32(uint8_t* ptr, float value) noexcept;

// Dolphin SDK 3x4 / 4x4 Matrix, 3D Vector, and Quaternion routines (aliasing-safe)
[[nodiscard]] bool vj_v11_mtx_concat(uint8_t* mem1, size_t mem1_size, uint32_t a_va, uint32_t b_va, uint32_t ab_va) noexcept;
[[nodiscard]] bool vj_v11_mtx_mult_vec(uint8_t* mem1, size_t mem1_size, uint32_t m_va, uint32_t src_va, uint32_t dst_va) noexcept;
[[nodiscard]] uint32_t vj_v11_mtx_inverse(uint8_t* mem1, size_t mem1_size, uint32_t src_va, uint32_t inv_va) noexcept;
[[nodiscard]] bool vj_v11_mtx_transpose(uint8_t* mem1, size_t mem1_size, uint32_t src_va, uint32_t dst_va) noexcept;
[[nodiscard]] bool vj_v11_mtx_look_at(
    uint8_t* mem1, size_t mem1_size, uint32_t dst_va, uint32_t cam_pos_va, uint32_t cam_up_va, uint32_t target_va) noexcept;
[[nodiscard]] bool vj_v11_mtx_perspective(
    uint8_t* mem1, size_t mem1_size, uint32_t dst_4x4_va, float fovy_deg, float aspect, float near_z, float far_z) noexcept;

[[nodiscard]] bool vj_v11_vec_normalize(uint8_t* mem1, size_t mem1_size, uint32_t src_va, uint32_t dst_va) noexcept;
[[nodiscard]] bool vj_v11_vec_cross_product(
    uint8_t* mem1, size_t mem1_size, uint32_t a_va, uint32_t b_va, uint32_t axb_va) noexcept;

[[nodiscard]] bool vj_v11_quat_mtx(uint8_t* mem1, size_t mem1_size, uint32_t q_dst_va, uint32_t m_src_va) noexcept;
[[nodiscard]] bool vj_v11_quat_slerp(
    uint8_t* mem1, size_t mem1_size, uint32_t p_va, uint32_t q_va, uint32_t r_va, float t) noexcept;

} // namespace vj
