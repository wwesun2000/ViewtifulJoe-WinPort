#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room GX Indirect Texture (TEV-Ind Bump) &
// Undersea Refraction / Fire Leo Heat Haze / Mach Speed Warp Evaluator
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct IndTex* identifiers to coexist cleanly with
// vj_gx_types.hpp and vj_gx_tev_hlsl_gen.hpp.
// ============================================================================

#include <array>
#include <cstdint>
#include <string>

namespace vj::gfx {

inline constexpr uint8_t kIndTexStageCount  = 4u;  // GX_INDTEXSTAGE0..3
inline constexpr uint8_t kIndTexMtxCount    = 3u;  // GX_ITM_0..2
inline constexpr uint8_t kIndTexTevStages   = 16u;

enum class IndTexFormat : uint8_t {
    Bits8 = 0u, // GX_ITF_8
    Bits5 = 1u, // GX_ITF_5
    Bits4 = 2u, // GX_ITF_4
    Bits3 = 3u  // GX_ITF_3
};

enum class IndTexBiasSel : uint8_t {
    None = 0u,
    S    = 1u,
    T    = 2u,
    ST   = 3u,
    U    = 4u,
    SU   = 5u,
    TU   = 6u,
    STU  = 7u
};

enum class IndTexWrap : uint8_t {
    Off   = 0u,
    Wrap256 = 1u,
    Wrap128 = 2u,
    Wrap64  = 3u,
    Wrap32  = 4u,
    Wrap16  = 5u,
    Wrap0   = 6u
};

enum class IndTexScale : uint8_t {
    Div1   = 0u,
    Div2   = 1u,
    Div4   = 2u,
    Div8   = 3u,
    Div16  = 4u,
    Div32  = 5u,
    Div64  = 6u,
    Div128 = 7u,
    Div256 = 8u
};

enum class IndTexEffectPreset : uint8_t {
    UnderseaRefraction = 0u,
    FireLeoHeatHaze    = 1u,
    MachSpeedWarp      = 2u
};

struct IndTexMtx2x3 {
    // 2x3 floating-point offset matrix + signed scale exponent [-17 .. +46]
    std::array<std::array<float, 3u>, 2u> m{};
    int8_t scale_exp = 0;
};

struct IndTexPackedMtx2x3 {
    // Fixed-point S1.10 (11-bit signed) elements matching GX BP indirect matrix registers
    std::array<std::array<int16_t, 3u>, 2u> q10{};
    int8_t scale_exp = 0;
};

struct IndTexOrderEntry {
    uint8_t     tex_coord = 0u;
    uint8_t     tex_map   = 0u;
    IndTexScale scale_s   = IndTexScale::Div1;
    IndTexScale scale_t   = IndTexScale::Div1;
};

struct IndTexTevBinding {
    bool          enabled      = false;
    uint8_t       ind_stage    = 0u;
    IndTexFormat  format       = IndTexFormat::Bits8;
    IndTexBiasSel bias_sel     = IndTexBiasSel::None;
    uint8_t       mtx_id       = 0u; // 0 = off, 1..3 = ITM_0..2
    IndTexWrap    wrap_s       = IndTexWrap::Off;
    IndTexWrap    wrap_t       = IndTexWrap::Off;
    bool          add_prev     = false;
    bool          utc_lod      = false;
};

struct IndTexUvDelta {
    float du = 0.0f;
    float dv = 0.0f;
    float wrapped_u = 0.0f;
    float wrapped_v = 0.0f;
};

struct IndTexUniformPayload {
    std::array<float, 8u> mtx_rows{}; // row0(a,b,c,scale), row1(d,e,f,max_delta)
    uint32_t              bias_mask  = 0u;
    uint32_t              wrap_s_mod = 0u;
    uint32_t              wrap_t_mod = 0u;
    uint32_t              format_id  = 0u;
};

class VjGxIndirectTexPass {
public:
    VjGxIndirectTexPass() noexcept = default;

    void reset() noexcept;

    bool gx_set_ind_tex_order(uint8_t ind_stage, uint8_t tex_coord, uint8_t tex_map) noexcept;
    bool gx_set_ind_tex_coord_scale(uint8_t ind_stage, IndTexScale scale_s, IndTexScale scale_t) noexcept;
    bool gx_set_ind_tex_mtx(uint8_t mtx_slot, const IndTexMtx2x3& mtx) noexcept;
    bool gx_set_tev_indirect(uint8_t tev_stage, const IndTexTevBinding& binding) noexcept;

    // Configures canonical Viewtiful Joe refraction / heat haze / Mach Speed warp presets.
    void apply_effect_preset(IndTexEffectPreset preset, float intensity = 1.0f) noexcept;

    // Packs 2x3 float matrix into GX S1.10 fixed-point registers (clamped to [-1024..+1023]).
    [[nodiscard]] static IndTexPackedMtx2x3 pack_ind_mtx_fixed(const IndTexMtx2x3& mtx) noexcept;
    [[nodiscard]] static uint32_t scale_divisor(IndTexScale s) noexcept;
    [[nodiscard]] static uint32_t wrap_modulus(IndTexWrap w) noexcept;

    // CPU reference evaluator for indirect UV perturbation (takes 8-bit indirect texel A/B/G -> S/T/U).
    [[nodiscard]] IndTexUvDelta evaluate_tev_indirect_uv(
        uint8_t tev_stage,
        float base_u,
        float base_v,
        uint8_t ind_s_u8,
        uint8_t ind_t_u8,
        uint8_t ind_u_u8
    ) const noexcept;

    // Generates unified HLSL/SPIR-V constant buffer payload & safe HLSL helper expression.
    [[nodiscard]] IndTexUniformPayload build_uniform_payload(uint8_t tev_stage) const noexcept;
    [[nodiscard]] std::string emit_hlsl_perturb_expr(uint8_t tev_stage) const;

    [[nodiscard]] const IndTexOrderEntry& order_entry(uint8_t ind_stage) const noexcept {
        return orders_[ind_stage % kIndTexStageCount];
    }
    [[nodiscard]] const IndTexMtx2x3& ind_mtx(uint8_t mtx_slot) const noexcept {
        return matrices_[mtx_slot % kIndTexMtxCount];
    }
    [[nodiscard]] const IndTexTevBinding& tev_binding(uint8_t tev_stage) const noexcept {
        return tev_bindings_[tev_stage % kIndTexTevStages];
    }

private:
    static float apply_format_and_bias(uint8_t raw_u8, IndTexFormat fmt, bool biased) noexcept;
    static float apply_wrap(float coord, IndTexWrap w) noexcept;

    std::array<IndTexOrderEntry, kIndTexStageCount> orders_{};
    std::array<IndTexMtx2x3, kIndTexMtxCount>       matrices_{};
    std::array<IndTexTevBinding, kIndTexTevStages>  tev_bindings_{};
};

} // namespace vj::gfx
