#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Production Host Wiring:
// Flipper GX FIFO -> Display List -> CP Vertex Loader -> XF Matrix/Lighting ->
// PE Alpha/Z Compare & Blend -> 192B UBO + Cached TEV HLSL/GLSL Shader Pipeline
// Standalone C++20, zero <windows.h> dependency, MSVC /W4 clean.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <list>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace vj::gfx {

inline constexpr std::size_t kProdGxVertexBytes   = 48u;
inline constexpr std::size_t kProdGxUboBytes      = 192u;
inline constexpr uint32_t    kProdGxMaxDlDepth    = 8u;
inline constexpr std::size_t kProdGxVatCount      = 8u;
inline constexpr uint32_t    kProdGxZ24Mask       = 0x00FFFFFFu;

struct ProdGxVertex {
    float pos[3]{0.0f, 0.0f, 0.0f};       // 12B
    float nrm[3]{0.0f, 0.0f, 1.0f};       // 12B
    float color[4]{1.0f, 1.0f, 1.0f, 1.0f}; // 16B
    float uv[2]{0.0f, 0.0f};              // 8B
};
static_assert(sizeof(ProdGxVertex) == kProdGxVertexBytes, "ProdGxVertex must remain 48-byte stride");

// 192-byte GPU uniform buffer layout with strict HLSL/GLSL std140 parity (12 x vec4).
struct ProdGxUniformBlock192 {
    float mvp_mtx[16]{
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f
    };                                          // 64B (offset 0)
    float tex_mtx[16]{
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f
    };                                          // 64B (offset 64)
    float tev_konst0[4]{1.0f, 1.0f, 1.0f, 1.0f}; // 16B (offset 128)
    float tev_reg0[4]{1.0f, 1.0f, 1.0f, 1.0f};   // 16B (offset 144)
    float alpha_z_params[4]{0.0f, 0.0f, 7.0f, 7.0f}; // 16B (offset 160): ref0, ref1, comp0, comp1
    float fog_cel_params[4]{0.0f, 0.0f, 1.0f, 0.0f}; // 16B (offset 176): fog_en, fog_start, fog_end, cel_mode
};
static_assert(sizeof(ProdGxUniformBlock192) == kProdGxUboBytes, "ProdGxUniformBlock192 must be exact 192 bytes");

enum class ProdGxCompareOp : uint8_t {
    Never   = 0u,
    Less    = 1u,
    Equal   = 2u,
    LEqual  = 3u,
    Greater = 4u,
    NEqual  = 5u,
    GEqual  = 6u,
    Always  = 7u
};

enum class ProdGxAlphaLogic : uint8_t {
    And  = 0u,
    Or   = 1u,
    Xor  = 2u,
    Xnor = 3u
};

enum class ProdGxBlendMode : uint8_t {
    None     = 0u,
    Blend    = 1u,
    Logic    = 2u,
    Subtract = 3u
};

struct ProdGxPeState {
    bool             z_compare_enable  = true;
    ProdGxCompareOp  z_func            = ProdGxCompareOp::LEqual;
    bool             z_update_enable   = true;
    bool             z_comp_before_tex = true;
    ProdGxCompareOp  alpha_comp0       = ProdGxCompareOp::Always;
    uint8_t          alpha_ref0        = 0u;
    ProdGxAlphaLogic alpha_logic       = ProdGxAlphaLogic::And;
    ProdGxCompareOp  alpha_comp1       = ProdGxCompareOp::Always;
    uint8_t          alpha_ref1        = 0u;
    ProdGxBlendMode  blend_mode        = ProdGxBlendMode::None;
    uint8_t          blend_src         = 4u; // SrcAlpha
    uint8_t          blend_dst         = 5u; // InvSrcAlpha
    bool             color_update      = true;
    bool             alpha_update      = true;
};

struct ProdGxPixel {
    uint8_t  r   = 0u;
    uint8_t  g   = 0u;
    uint8_t  b   = 0u;
    uint8_t  a   = 255u;
    uint32_t z24 = kProdGxZ24Mask;
};

struct ProdGxPixelEvalResult {
    bool        passed_z     = false;
    bool        passed_alpha = false;
    bool        wrote_color  = false;
    bool        wrote_z      = false;
    ProdGxPixel out_pixel{};
};

struct ProdGxTevStageDesc {
    uint32_t color_env = 0u;
    uint32_t alpha_env = 0u;
    uint8_t  tex_map   = 0u;
    bool     tex_enable = false;
};

struct ProdGxShaderDesc {
    uint8_t                            num_tev_stages = 1u;
    std::array<ProdGxTevStageDesc, 16> stages{};
    ProdGxPeState                      pe_state{};
    bool                               fog_enable = false;
    uint8_t                            cel_mode   = 0u;
};

struct ProdGxCompiledShader {
    uint64_t    hash              = 0ull;
    uint8_t     active_tev_stages = 1u;
    bool        has_alpha_compare = false;
    bool        has_fog           = false;
    bool        from_cache        = false;
    std::string entry_point       = "ps_main";
    std::string hlsl_profile      = "ps_5_0";
    std::string hlsl_source{};
    std::string glsl_source{};
};

struct ProdGxDrawBatch {
    uint8_t               prim_opcode  = 0u;
    uint8_t               vat_index    = 0u;
    std::size_t           first_vertex = 0u;
    std::size_t           vertex_count = 0u;
    uint64_t              shader_hash  = 0ull;
    ProdGxUniformBlock192 ubo{};
};

enum class ProdGxFifoStatus : uint8_t {
    Ok = 0u,
    TruncatedPacket,
    MaxDlDepthExceeded,
    DlMemoryReadFailed,
    UnknownOpcode
};

struct ProdGxFifoReport {
    ProdGxFifoStatus status              = ProdGxFifoStatus::Ok;
    std::size_t      bytes_consumed      = 0u;
    uint32_t         commands_parsed     = 0u;
    uint32_t         cp_writes           = 0u;
    uint32_t         xf_writes           = 0u;
    uint32_t         bp_writes           = 0u;
    uint32_t         display_list_calls  = 0u;
    uint32_t         draw_batches_emitted = 0u;
    uint32_t         vertices_decoded    = 0u;
};

struct ProdGxShaderCacheStats {
    std::size_t capacity       = 128u;
    std::size_t entries        = 0u;
    uint64_t    total_compiles = 0ull;
    uint64_t    cache_hits     = 0ull;
    uint64_t    cache_misses   = 0ull;
};

using ProdGxReadMemFn = std::function<bool(uint32_t addr, uint8_t* dst, std::size_t len)>;

class VjProdGxFifoHardwarePipeline {
public:
    explicit VjProdGxFifoHardwarePipeline(std::size_t shader_cache_cap = 128u);

    void reset();

    // Processes raw Flipper big-endian GX FIFO bytes (CP 0x08, XF 0x10, DL 0x40, BP 0x61, Draw 0x80..0xBF, NOP 0x00).
    [[nodiscard]] ProdGxFifoReport process_fifo_stream(
        std::span<const uint8_t> fifo_bytes,
        const ProdGxReadMemFn& read_mem = {}
    );

    // Evaluates PE Z-compare, dual Alpha Compare, and EFB blending for a single fragment.
    [[nodiscard]] static ProdGxPixelEvalResult evaluate_pe_pixel(
        const ProdGxPeState& st,
        ProdGxPixel src,
        ProdGxPixel dst
    ) noexcept;

    // Compiles or retrieves cached parity HLSL PS_5_0 & Vulkan GLSL 450 shader program.
    [[nodiscard]] ProdGxCompiledShader compile_or_get_shader(const ProdGxShaderDesc& desc);

    // Checks HLSL source for forbidden reserved tokens ("pass", "in", "out", "sample").
    [[nodiscard]] static bool find_forbidden_hlsl_keyword(
        std::string_view hlsl_src,
        std::string& out_token
    );

    [[nodiscard]] ProdGxUniformBlock192 build_current_ubo() const noexcept;
    [[nodiscard]] ProdGxShaderDesc current_shader_desc() const noexcept;

    [[nodiscard]] const std::vector<ProdGxVertex>& vertices() const noexcept { return vertices_; }
    [[nodiscard]] const std::vector<ProdGxDrawBatch>& draw_batches() const noexcept { return batches_; }
    [[nodiscard]] const ProdGxPeState& pe_state() const noexcept { return pe_state_; }
    [[nodiscard]] ProdGxShaderCacheStats shader_cache_stats() const noexcept;

private:
    struct LruShaderNode {
        uint64_t             hash = 0ull;
        ProdGxCompiledShader program{};
    };

    ProdGxFifoStatus decode_stream_recursive(
        std::span<const uint8_t> bytes,
        const ProdGxReadMemFn& read_mem,
        uint32_t dl_depth,
        ProdGxFifoReport& rep,
        std::size_t& local_consumed
    );
    void handle_cp_reg(uint8_t reg, uint32_t val) noexcept;
    void handle_xf_reg(uint16_t addr, uint32_t val) noexcept;
    void handle_bp_reg(uint8_t reg, uint32_t val) noexcept;
    bool decode_draw_vertices(
        uint8_t prim_opcode,
        uint8_t vat_idx,
        uint16_t vtx_count,
        std::span<const uint8_t> bytes,
        std::size_t& cursor
    );

    void transform_and_light_vertex(ProdGxVertex& v) const noexcept;
    static uint16_t read_be16(const uint8_t* p) noexcept;
    static uint32_t read_be32(const uint8_t* p) noexcept;
    static float read_be_f32(const uint8_t* p) noexcept;
    static bool eval_cmp(ProdGxCompareOp op, uint32_t lhs, uint32_t rhs) noexcept;
    static uint64_t hash_shader_desc(const ProdGxShaderDesc& desc) noexcept;
    static std::string emit_hlsl_ps50(const ProdGxShaderDesc& desc, uint64_t hash, bool has_alpha);
    static std::string emit_glsl_vk450(const ProdGxShaderDesc& desc, uint64_t hash, bool has_alpha);

    // CP state
    uint32_t vcd_lo_ = 0x00000200u; // default POS = Direct
    uint32_t vcd_hi_ = 0u;
    std::array<uint32_t, kProdGxVatCount> vat_a_{};
    std::array<uint32_t, kProdGxVatCount> vat_b_{};
    std::array<uint32_t, kProdGxVatCount> vat_c_{};

    // XF state
    std::array<float, 16> pos_mtx_{
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f
    };
    std::array<float, 9> nrm_mtx_{
        1.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 1.0f
    };
    std::array<float, 16> proj_mtx_{
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f
    };
    std::array<float, 4> light0_color_{1.0f, 1.0f, 1.0f, 1.0f};
    std::array<float, 3> light0_dir_{0.0f, 0.0f, 1.0f};
    std::array<float, 4> mat0_color_{1.0f, 1.0f, 1.0f, 1.0f};
    std::array<float, 4> amb0_color_{0.2f, 0.2f, 0.2f, 1.0f};
    bool                 lighting_en_ = false;

    // BP / PE / TEV state
    ProdGxPeState                      pe_state_{};
    uint8_t                            num_tev_stages_ = 1u;
    std::array<ProdGxTevStageDesc, 16> tev_stages_{};
    std::array<float, 4>               tev_konst0_{1.0f, 1.0f, 1.0f, 1.0f};
    std::array<float, 4>               tev_reg0_{1.0f, 1.0f, 1.0f, 1.0f};
    bool                               fog_enable_ = false;
    float                              fog_start_  = 0.0f;
    float                              fog_end_    = 1.0f;
    uint8_t                            cel_mode_   = 0u;

    // Geometry & Shader Cache
    std::vector<ProdGxVertex>    vertices_{};
    std::vector<ProdGxDrawBatch> batches_{};

    std::size_t                                                         shader_cache_cap_ = 128u;
    std::list<LruShaderNode>                                            shader_lru_{};
    std::unordered_map<uint64_t, std::list<LruShaderNode>::iterator>    shader_index_{};
    uint64_t                                                            shader_compiles_  = 0ull;
    uint64_t                                                            shader_hits_      = 0ull;
    uint64_t                                                            shader_misses_    = 0ull;
};

} // namespace vj::gfx
