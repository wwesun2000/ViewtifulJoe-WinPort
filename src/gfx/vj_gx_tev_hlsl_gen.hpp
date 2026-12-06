#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <list>
#include <string>
#include <string_view>
#include <unordered_map>

namespace vj::gfx {

inline constexpr uint8_t kMaxGxTevStages = 16u;
inline constexpr uint8_t kTevTexDisabled = 0xFFu;

enum class TevColorArg : uint8_t {
    CPrev = 0u,
    APrev = 1u,
    C0    = 2u,
    A0    = 3u,
    C1    = 4u,
    A1    = 5u,
    C2    = 6u,
    A2    = 7u,
    TexC  = 8u,
    TexA  = 9u,
    RasC  = 10u,
    RasA  = 11u,
    One   = 12u,
    Half  = 13u,
    Konst = 14u,
    Zero  = 15u
};

enum class TevAlphaArg : uint8_t {
    APrev = 0u,
    A0    = 1u,
    A1    = 2u,
    A2    = 3u,
    TexA  = 4u,
    RasA  = 5u,
    Konst = 6u,
    Zero  = 7u
};

enum class TevOp : uint8_t {
    Add         = 0u,
    Sub         = 1u,
    CompR8Gt    = 8u,
    CompR8Eq    = 9u,
    CompGr16Gt  = 10u,
    CompGr16Eq  = 11u,
    CompBgr24Gt = 12u,
    CompBgr24Eq = 13u,
    CompRgb8Gt  = 14u,
    CompRgb8Eq  = 15u
};

enum class TevBias : uint8_t {
    Zero    = 0u,
    AddHalf = 1u,
    SubHalf = 2u
};

enum class TevScale : uint8_t {
    Scale1  = 0u,
    Scale2  = 1u,
    Scale4  = 2u,
    Divide2 = 3u
};

enum class TevRegId : uint8_t {
    Prev = 0u,
    Reg0 = 1u,
    Reg1 = 2u,
    Reg2 = 3u
};

enum class TevKColorSel : uint8_t {
    Const8_8 = 0u,
    Const7_8 = 1u,
    Const6_8 = 2u,
    Const5_8 = 3u,
    Const4_8 = 4u,
    Const3_8 = 5u,
    Const2_8 = 6u,
    Const1_8 = 7u,
    K0       = 12u,
    K1       = 13u,
    K2       = 14u,
    K3       = 15u,
    K0_R     = 16u,
    K1_R     = 17u,
    K2_R     = 18u,
    K3_R     = 19u,
    K0_G     = 20u,
    K1_G     = 21u,
    K2_G     = 22u,
    K3_G     = 23u,
    K0_B     = 24u,
    K1_B     = 25u,
    K2_B     = 26u,
    K3_B     = 27u,
    K0_A     = 28u,
    K1_A     = 29u,
    K2_A     = 30u,
    K3_A     = 31u
};

enum class TevKAlphaSel : uint8_t {
    Const8_8 = 0u,
    Const7_8 = 1u,
    Const6_8 = 2u,
    Const5_8 = 3u,
    Const4_8 = 4u,
    Const3_8 = 5u,
    Const2_8 = 6u,
    Const1_8 = 7u,
    K0_R     = 16u,
    K1_R     = 17u,
    K2_R     = 18u,
    K3_R     = 19u,
    K0_G     = 20u,
    K1_G     = 21u,
    K2_G     = 22u,
    K3_G     = 23u,
    K0_B     = 24u,
    K1_B     = 25u,
    K2_B     = 26u,
    K3_B     = 27u,
    K0_A     = 28u,
    K1_A     = 29u,
    K2_A     = 30u,
    K3_A     = 31u
};

enum class AlphaCompareFunc : uint8_t {
    Never   = 0u,
    Less    = 1u,
    Equal   = 2u,
    LEqual  = 3u,
    Greater = 4u,
    NEqual  = 5u,
    GEqual  = 6u,
    Always  = 7u
};

enum class AlphaCompareLogic : uint8_t {
    And  = 0u,
    Or   = 1u,
    Xor  = 2u,
    Xnor = 3u
};

enum class FogMode : uint8_t {
    None    = 0u,
    Linear  = 2u,
    Exp     = 4u,
    Exp2    = 5u,
    RevExp  = 6u,
    RevExp2 = 7u
};

enum class CloverCelMode : uint8_t {
    Off                = 0u,
    ToonRamp3Band      = 1u, // 3-step Viewtiful Joe comic shading ramp
    BackfaceInkOutline = 2u, // Constant black ink silhouette pass
    VfxFilmTint        = 3u  // Slow / Mach Speed / Zoom film grade modulation
};

struct TevStageDesc {
    TevColorArg  color_a        = TevColorArg::Zero;
    TevColorArg  color_b        = TevColorArg::Zero;
    TevColorArg  color_c        = TevColorArg::Zero;
    TevColorArg  color_d        = TevColorArg::CPrev;
    TevOp        color_op       = TevOp::Add;
    TevBias      color_bias     = TevBias::Zero;
    TevScale     color_scale    = TevScale::Scale1;
    bool         color_clamp    = true;
    TevRegId     color_dest     = TevRegId::Prev;

    TevAlphaArg  alpha_a        = TevAlphaArg::Zero;
    TevAlphaArg  alpha_b        = TevAlphaArg::Zero;
    TevAlphaArg  alpha_c        = TevAlphaArg::Zero;
    TevAlphaArg  alpha_d        = TevAlphaArg::APrev;
    TevOp        alpha_op       = TevOp::Add;
    TevBias      alpha_bias     = TevBias::Zero;
    TevScale     alpha_scale    = TevScale::Scale1;
    bool         alpha_clamp    = true;
    TevRegId     alpha_dest     = TevRegId::Prev;

    TevKColorSel kcolor_sel     = TevKColorSel::Const8_8;
    TevKAlphaSel kalpha_sel     = TevKAlphaSel::Const8_8;
    uint8_t      tex_map_slot   = kTevTexDisabled; // 0..7 or kTevTexDisabled
    uint8_t      tex_coord_slot = 0u;              // 0..7
    uint8_t      ras_channel    = 0u;              // 0 = COLOR0, 1 = COLOR1
};

struct TevAlphaCompareDesc {
    AlphaCompareFunc  func0 = AlphaCompareFunc::Always;
    AlphaCompareFunc  func1 = AlphaCompareFunc::Always;
    AlphaCompareLogic logic = AlphaCompareLogic::And;
};

struct TevPipelineKey {
    uint8_t                              num_stages = 1u; // Clamped to [1, 16]
    std::array<TevStageDesc, kMaxGxTevStages> stages{};
    TevAlphaCompareDesc                  alpha_cmp{};
    FogMode                              fog_mode   = FogMode::None;
    CloverCelMode                        cel_mode   = CloverCelMode::Off;
};

struct GeneratedHlslShader {
    uint64_t    key_hash       = 0u;
    std::string entry_point    = "ps_main";
    std::string target_profile = "ps_5_0";
    std::string hlsl_source{};
    uint8_t     active_stages  = 0u;
    uint8_t     texture_mask   = 0u;
};

struct TevCacheStats {
    size_t   entries   = 0u;
    size_t   capacity  = 0u;
    uint64_t hits      = 0u;
    uint64_t misses    = 0u;
    uint64_t evictions = 0u;
};

class GxTevShaderGenerator {
public:
    // Stable 64-bit FNV-1a pipeline key hash (ignores inactive stages >= num_stages)
    [[nodiscard]] static uint64_t compute_pipeline_hash(const TevPipelineKey& key) noexcept;

    // Generates complete HLSL PS_5_0 shader source without reserved keyword identifier collisions
    [[nodiscard]] static GeneratedHlslShader generate_ps50(const TevPipelineKey& key);

    // Static identifier hygiene validator (ensures 'pass', 'in', 'out', 'sample', etc. are never emitted as variable names)
    [[nodiscard]] static bool find_forbidden_hlsl_identifier(std::string_view hlsl_src, std::string& out_token);
};

class GxTevShaderCache {
public:
    explicit GxTevShaderCache(size_t max_entries = 256u);

    [[nodiscard]] const GeneratedHlslShader& get_or_generate(const TevPipelineKey& key);
    void clear() noexcept;
    [[nodiscard]] TevCacheStats stats() const noexcept;

private:
    struct CacheNode {
        GeneratedHlslShader           shader{};
        std::list<uint64_t>::iterator lru_it{};
    };

    size_t                                     capacity_  = 256u;
    std::list<uint64_t>                        lru_order_{};
    std::unordered_map<uint64_t, CacheNode>    table_{};
    uint64_t                                   hits_      = 0u;
    uint64_t                                   misses_    = 0u;
    uint64_t                                   evictions_ = 0u;
};

} // namespace vj::gfx
