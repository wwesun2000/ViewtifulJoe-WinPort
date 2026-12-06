#include "vj_gx_tev_hlsl_gen.hpp"

#include <cstdint>
#include <iostream>
#include <string>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "FAIL at line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check((expr), #expr, __LINE__)

bool braces_balanced(const std::string& src) {
    int depth = 0;
    for (char c : src) {
        if (c == '{') { ++depth; }
        if (c == '}') {
            --depth;
            if (depth < 0) { return false; }
        }
    }
    return depth == 0;
}

void test_16_stage_tev_and_keyword_hygiene() {
    using namespace vj::gfx;

    TevPipelineKey key{};
    key.num_stages = 16u;
    for (uint8_t i = 0u; i < 16u; ++i) {
        auto& st = key.stages[i];
        st.color_a        = TevColorArg::TexC;
        st.color_b        = TevColorArg::Konst;
        st.color_c        = TevColorArg::RasC;
        st.color_d        = TevColorArg::CPrev;
        st.color_op       = (i % 3u == 0u) ? TevOp::Add : ((i % 3u == 1u) ? TevOp::Sub : TevOp::CompR8Gt);
        st.color_bias     = (i % 2u == 0u) ? TevBias::AddHalf : TevBias::SubHalf;
        st.color_scale    = (i % 2u == 0u) ? TevScale::Scale2 : TevScale::Divide2;
        st.color_clamp    = (i != 7u);
        st.color_dest     = static_cast<TevRegId>(i & 3u);
        st.alpha_a        = TevAlphaArg::TexA;
        st.alpha_b        = TevAlphaArg::Konst;
        st.alpha_c        = TevAlphaArg::RasA;
        st.alpha_d        = TevAlphaArg::APrev;
        st.kcolor_sel     = static_cast<TevKColorSel>(static_cast<uint8_t>(TevKColorSel::K0) + (i & 3u));
        st.kalpha_sel     = static_cast<TevKAlphaSel>(static_cast<uint8_t>(TevKAlphaSel::K0_A) + (i & 3u));
        st.tex_map_slot   = static_cast<uint8_t>(i & 7u);
        st.tex_coord_slot = static_cast<uint8_t>(i & 3u);
        st.ras_channel    = static_cast<uint8_t>(i & 1u);
    }
    key.alpha_cmp.func0 = AlphaCompareFunc::Greater;
    key.alpha_cmp.func1 = AlphaCompareFunc::LEqual;
    key.alpha_cmp.logic = AlphaCompareLogic::And;
    key.fog_mode        = FogMode::Exp2;
    key.cel_mode        = CloverCelMode::ToonRamp3Band;

    const auto shader = GxTevShaderGenerator::generate_ps50(key);
    VJ_CHECK(shader.active_stages == 16u);
    VJ_CHECK(shader.texture_mask == 0xFFu);
    VJ_CHECK(shader.entry_point == "ps_main");
    VJ_CHECK(shader.target_profile == "ps_5_0");
    VJ_CHECK(braces_balanced(shader.hlsl_source));
    VJ_CHECK(shader.hlsl_source.find("// TEV Stage 15") != std::string::npos);
    VJ_CHECK(shader.hlsl_source.find("discard;") != std::string::npos);
    VJ_CHECK(shader.hlsl_source.find("vj_band") != std::string::npos);
    VJ_CHECK(shader.hlsl_source.find("vj_fog_f") != std::string::npos);

    std::string offender;
    VJ_CHECK(!GxTevShaderGenerator::find_forbidden_hlsl_identifier(shader.hlsl_source, offender));

    // Verify validator catches forbidden HLSL keywords on synthetic bad snippet
    VJ_CHECK(GxTevShaderGenerator::find_forbidden_hlsl_identifier("float pass = 1.0;", offender) && offender == "pass");
    VJ_CHECK(GxTevShaderGenerator::find_forbidden_hlsl_identifier("float4 sample = 0;", offender) && offender == "sample");
    VJ_CHECK(GxTevShaderGenerator::find_forbidden_hlsl_identifier("void f(in float x) {}", offender) && offender == "in");
}

void test_hash_stability_clover_permutations_and_lru_cache() {
    using namespace vj::gfx;

    TevPipelineKey k1{};
    k1.num_stages = 2u;
    k1.stages[0].tex_map_slot = 0u;
    k1.stages[0].color_a      = TevColorArg::TexC;
    k1.stages[0].color_d      = TevColorArg::Zero;
    k1.stages[1].color_d      = TevColorArg::CPrev;
    k1.cel_mode               = CloverCelMode::ToonRamp3Band;

    // Mutating inactive stage 5 must NOT change hash
    TevPipelineKey k1_copy = k1;
    k1_copy.stages[5].color_op = TevOp::Sub;
    VJ_CHECK(GxTevShaderGenerator::compute_pipeline_hash(k1) ==
             GxTevShaderGenerator::compute_pipeline_hash(k1_copy));

    // Clover backface ink outline & VFX film tint permutations produce distinct hashes & valid HLSL
    TevPipelineKey k_ink = k1;
    k_ink.cel_mode = CloverCelMode::BackfaceInkOutline;
    TevPipelineKey k_vfx = k1;
    k_vfx.cel_mode = CloverCelMode::VfxFilmTint;

    VJ_CHECK(GxTevShaderGenerator::compute_pipeline_hash(k1) !=
             GxTevShaderGenerator::compute_pipeline_hash(k_ink));
    VJ_CHECK(GxTevShaderGenerator::compute_pipeline_hash(k_ink) !=
             GxTevShaderGenerator::compute_pipeline_hash(k_vfx));

    std::string offender;
    const auto s_ink = GxTevShaderGenerator::generate_ps50(k_ink);
    const auto s_vfx = GxTevShaderGenerator::generate_ps50(k_vfx);
    VJ_CHECK(braces_balanced(s_ink.hlsl_source) && !GxTevShaderGenerator::find_forbidden_hlsl_identifier(s_ink.hlsl_source, offender));
    VJ_CHECK(braces_balanced(s_vfx.hlsl_source) && !GxTevShaderGenerator::find_forbidden_hlsl_identifier(s_vfx.hlsl_source, offender));

    // Bounded LRU cache (capacity = 2)
    GxTevShaderCache cache(2u);
    const uint64_t h1     = cache.get_or_generate(k1).key_hash;
    const uint64_t h2     = cache.get_or_generate(k_ink).key_hash;
    const uint64_t h1_hit = cache.get_or_generate(k1).key_hash;
    VJ_CHECK(h1 == h1_hit);
    VJ_CHECK(cache.stats().hits == 1u && cache.stats().misses == 2u && cache.stats().evictions == 0u);

    // Inserting 3rd distinct shader evicts k_ink (LRU)
    const uint64_t h3 = cache.get_or_generate(k_vfx).key_hash;
    VJ_CHECK(h3 != h2);
    VJ_CHECK(cache.stats().entries == 2u && cache.stats().evictions == 1u);
}

} // namespace

int main() {
    test_16_stage_tev_and_keyword_hygiene();
    test_hash_stability_clover_permutations_and_lru_cache();

    std::cout << "test_gx_tev_hlsl_gen: passed=" << g_passed
              << " failed=" << g_failed << "\n";
    return (g_failed == 0) ? 0 : 1;
}
