#include "gfx/vj_host_tev_shader_compiler.hpp"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>

namespace {

int g_assertions = 0;

void require_true(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expr);
        std::exit(1);
    }
}

#define CHECK(expr) require_true((expr), #expr, __LINE__)

} // namespace

int main() {
    using namespace vj::gfx;

    VjHostTevShaderCompiler compiler(4u);

    // 1. Cel-shaded multi-stage toon preset
    const HostTevShaderDesc cel_desc = VjHostTevShaderCompiler::build_cel_toon_preset(3u);
    bool was_hit = true;
    const HostTevCompiledProgram& cel_prog = compiler.compile(cel_desc, &was_hit);

    CHECK(!was_hit);
    CHECK(!cel_prog.from_cache);
    CHECK(cel_prog.descriptor_hash != 0ull);
    CHECK(cel_prog.active_tev_stages == 3u);
    CHECK(cel_prog.active_ind_stages == 0u);
    CHECK(cel_prog.has_alpha_compare);
    CHECK(!cel_prog.has_fog);
    CHECK((cel_prog.texture_slot_mask & 0x03u) == 0x03u);
    CHECK(cel_prog.hlsl_source.find("ps_main") != std::string::npos);
    CHECK(cel_prog.hlsl_source.find("clip(-1.0)") != std::string::npos);
    CHECK(cel_prog.glsl_source.find("#version 450") != std::string::npos);
    CHECK(cel_prog.glsl_source.find("discard;") != std::string::npos);

    std::string bad_tok;
    CHECK(!VjHostTevShaderCompiler::find_forbidden_hlsl_keyword(cel_prog.hlsl_source, bad_tok));

    // 2. Cache hit reuse on identical cel descriptor
    const HostTevCompiledProgram& cel_prog_cached = compiler.compile(cel_desc, &was_hit);
    CHECK(was_hit);
    CHECK(cel_prog_cached.from_cache);
    CHECK(cel_prog_cached.descriptor_hash == cel_prog.descriptor_hash);

    // 3. Undersea water refraction preset (Indirect Bump + PerspExp Fog)
    const HostTevShaderDesc water_desc = VjHostTevShaderCompiler::build_undersea_water_preset();
    const HostTevCompiledProgram& water_prog = compiler.compile(water_desc, &was_hit);
    CHECK(!was_hit);
    CHECK(water_prog.active_tev_stages == 3u);
    CHECK(water_prog.active_ind_stages == 1u);
    CHECK(water_prog.has_fog);
    CHECK(water_prog.hlsl_source.find("ind_delta") != std::string::npos);
    CHECK(water_prog.hlsl_source.find("exp2(-8.0 * fog_f)") != std::string::npos);
    CHECK(water_prog.glsl_source.find("ind_delta") != std::string::npos);
    CHECK(water_prog.glsl_source.find("exp2(-8.0 * fog_f)") != std::string::npos);
    CHECK(!VjHostTevShaderCompiler::find_forbidden_hlsl_keyword(water_prog.hlsl_source, bad_tok));

    // 4. Fire Leo heat haze preset (4 TEV + Indirect add_prev + AlphaCompare + PerspLin Fog)
    const HostTevShaderDesc heat_desc = VjHostTevShaderCompiler::build_fire_leo_heat_preset();
    const HostTevCompiledProgram& heat_prog = compiler.compile(heat_desc, &was_hit);
    CHECK(!was_hit);
    CHECK(heat_prog.active_tev_stages == 4u);
    CHECK(heat_prog.active_ind_stages == 1u);
    CHECK(heat_prog.has_alpha_compare);
    CHECK(heat_prog.has_fog);
    CHECK(heat_prog.hlsl_source.find("ind_delta += ind_accum_uv;") != std::string::npos);
    CHECK(heat_prog.glsl_source.find("ind_delta += ind_accum_uv;") != std::string::npos);
    CHECK(!VjHostTevShaderCompiler::find_forbidden_hlsl_keyword(heat_prog.hlsl_source, bad_tok));

    // 5. Full 16-stage TEV stress compilation + keyword hygiene
    HostTevShaderDesc full16 = VjHostTevShaderCompiler::build_cel_toon_preset(16u);
    full16.cel_mode = HostTevCelMode::BackfaceInkOutline;
    const HostTevCompiledProgram& full16_prog = compiler.compile(full16, &was_hit);
    CHECK(!was_hit);
    CHECK(full16_prog.active_tev_stages == 16u);
    CHECK(full16_prog.hlsl_source.find("TEV Stage 15") != std::string::npos);
    CHECK(full16_prog.glsl_source.find("TEV Stage 15") != std::string::npos);
    CHECK(!VjHostTevShaderCompiler::find_forbidden_hlsl_keyword(full16_prog.hlsl_source, bad_tok));

    // 6. LRU eviction check (capacity = 4, inserting 5th unique shader evicts oldest)
    vj::GXDrawBatch batch{};
    batch.has_texture = true;
    batch.has_stage1_tex = true;
    batch.alpha_compare.comp0 = vj::GX_CMP_GREATER;
    batch.alpha_compare.ref0 = 128u;
    const HostTevShaderDesc batch_desc = VjHostTevShaderCompiler::from_gx_draw_batch(batch);
    const HostTevCompiledProgram& batch_prog = compiler.compile(batch_desc, &was_hit);
    CHECK(!was_hit);
    CHECK(batch_prog.active_tev_stages == 2u);
    CHECK(batch_prog.has_alpha_compare);
    CHECK(!VjHostTevShaderCompiler::find_forbidden_hlsl_keyword(batch_prog.hlsl_source, bad_tok));

    const HostTevCompilerStats st = compiler.stats();
    CHECK(st.current_entries == 4u);
    CHECK(st.evictions == 1ull);
    CHECK(st.cache_hits == 1ull);
    CHECK(st.cache_misses == 5ull);
    CHECK(compiler.contains_hash(batch_prog.descriptor_hash));

    // 7. Forbidden keyword detector positive checks
    CHECK(VjHostTevShaderCompiler::find_forbidden_hlsl_keyword("float sample = 1.0;", bad_tok));
    CHECK(bad_tok == "sample");
    CHECK(VjHostTevShaderCompiler::find_forbidden_hlsl_keyword("float pass = 0.0;", bad_tok));
    CHECK(bad_tok == "pass");
    CHECK(VjHostTevShaderCompiler::find_forbidden_hlsl_keyword("void f(in float x, out float y) {}", bad_tok));
    CHECK(bad_tok == "in");

    std::printf("ALL %d ASSERTIONS PASSED (test_host_tev_shader_compiler)\n", g_assertions);
    return 0;
}
