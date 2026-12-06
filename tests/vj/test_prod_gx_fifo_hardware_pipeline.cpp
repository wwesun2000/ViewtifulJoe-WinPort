#include "vj_prod_gx_fifo_hardware_pipeline.hpp"

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_assertions_passed = 0;
int g_assertions_failed = 0;

void check(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_assertions_passed;
    } else {
        ++g_assertions_failed;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check(static_cast<bool>(expr), #expr, __LINE__)

void push_be16(std::vector<uint8_t>& buf, uint16_t v) {
    buf.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
    buf.push_back(static_cast<uint8_t>(v & 0xFFu));
}

void push_be32(std::vector<uint8_t>& buf, uint32_t v) {
    buf.push_back(static_cast<uint8_t>((v >> 24u) & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 16u) & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
    buf.push_back(static_cast<uint8_t>(v & 0xFFu));
}

void push_be_f32(std::vector<uint8_t>& buf, float f) {
    push_be32(buf, std::bit_cast<uint32_t>(f));
}

void emit_cp(std::vector<uint8_t>& buf, uint8_t reg, uint32_t val) {
    buf.push_back(0x08u);
    buf.push_back(reg);
    push_be32(buf, val);
}

void emit_bp(std::vector<uint8_t>& buf, uint8_t reg, uint32_t val24) {
    buf.push_back(0x61u);
    push_be32(buf, (static_cast<uint32_t>(reg) << 24u) | (val24 & 0x00FFFFFFu));
}

void emit_xf_words(std::vector<uint8_t>& buf, uint16_t base_addr, const std::vector<uint32_t>& words) {
    buf.push_back(0x10u);
    push_be16(buf, static_cast<uint16_t>(words.size() - 1u));
    push_be16(buf, base_addr);
    for (const uint32_t w : words) {
        push_be32(buf, w);
    }
}

void emit_xf_floats(std::vector<uint8_t>& buf, uint16_t base_addr, const std::vector<float>& vals) {
    std::vector<uint32_t> words{};
    words.reserve(vals.size());
    for (const float f : vals) {
        words.push_back(std::bit_cast<uint32_t>(f));
    }
    emit_xf_words(buf, base_addr, words);
}

} // namespace

int main() {
    using namespace vj::gfx;

    // 1. Verify strict struct sizes (48B vertex stride, 192B UBO parity)
    VJ_CHECK(sizeof(ProdGxVertex) == 48u);
    VJ_CHECK(sizeof(ProdGxUniformBlock192) == 192u);

    VjProdGxFifoHardwarePipeline pipe(32u);

    // 2. Build a Display List containing a Triangle primitive (3 vertices: POS + NRM + CLR0 + UV0)
    const uint32_t kDlAddr = (uint32_t{1u} << 31u) + 0x00250000u;
    std::vector<uint8_t> dl_stream{};
    dl_stream.push_back(0x90u); // GX_TRIANGLES, VAT 0
    push_be16(dl_stream, 3u);
    const float tri_pos[3][3] = {{0.0f, 1.0f, 0.0f}, {-1.0f, -1.0f, 0.0f}, {1.0f, -1.0f, 0.0f}};
    const float tri_uv[3][2]  = {{0.5f, 0.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}};
    for (int v = 0; v < 3; ++v) {
        push_be_f32(dl_stream, tri_pos[v][0]);
        push_be_f32(dl_stream, tri_pos[v][1]);
        push_be_f32(dl_stream, tri_pos[v][2]);
        push_be_f32(dl_stream, 0.0f);
        push_be_f32(dl_stream, 0.0f);
        push_be_f32(dl_stream, 1.0f);
        dl_stream.push_back(255u);
        dl_stream.push_back(128u);
        dl_stream.push_back(64u);
        dl_stream.push_back(255u);
        push_be_f32(dl_stream, tri_uv[v][0]);
        push_be_f32(dl_stream, tri_uv[v][1]);
    }

    auto read_mem = [&](uint32_t addr, uint8_t* dst, std::size_t len) -> bool {
        if (addr == kDlAddr && len == dl_stream.size()) {
            std::memcpy(dst, dl_stream.data(), len);
            return true;
        }
        return false;
    };

    // 3. Build main Big-Endian GX FIFO packet stream: CP + XF + BP + Display List Call + Second Draw
    std::vector<uint8_t> fifo{};
    fifo.push_back(0x00u); // NOP
    // CP: VCD_LO = POS(Direct) | NRM(Direct) | CLR0(Direct); VCD_HI = TEX0(Direct)
    emit_cp(fifo, 0x50u, (1u << 9u) | (1u << 11u) | (1u << 13u));
    emit_cp(fifo, 0x60u, 1u);

    // XF: Position matrix with translation (+10, +20, -5), light0 color + dir, enable lighting
    emit_xf_floats(fifo, 0x0000u, {
        1.0f, 0.0f, 0.0f, 10.0f,
        0.0f, 1.0f, 0.0f, 20.0f,
        0.0f, 0.0f, 1.0f, -5.0f
    });
    emit_xf_words(fifo, 0x0603u, {0xFFFFFFFFu}); // Light 0 white
    emit_xf_floats(fifo, 0x060Du, {0.0f, 0.0f, 1.0f});
    emit_xf_words(fifo, 0x100Eu, {0x00000002u}); // Enable lighting on channel 0

    // BP: GenMode (3 TEV stages), ZMode (enable=1, LEqual=3, update=1), BlendMode (blend=1), AlphaCompare (GEqual ref 128), Fog+Cel
    emit_bp(fifo, 0x00u, (2u << 10u)); // 3 TEV stages
    emit_bp(fifo, 0x40u, 1u | (3u << 1u) | (1u << 4u));
    emit_bp(fifo, 0x41u, 1u | (1u << 3u) | (1u << 4u) | (5u << 5u) | (4u << 8u));
    emit_bp(fifo, 0xF3u, 128u | (0u << 8u) | (6u << 16u) | (7u << 19u) | (0u << 22u)); // GEqual 128 AND Always
    emit_bp(fifo, 0xEEu, 1u | (1u << 8u)); // Fog enabled, Cel mode 1

    // Call Display List twice -> second draw hits cached TEV shader!
    for (int call = 0; call < 2; ++call) {
        fifo.push_back(0x40u);
        push_be32(fifo, kDlAddr);
        push_be32(fifo, static_cast<uint32_t>(dl_stream.size()));
    }

    const ProdGxFifoReport rep = pipe.process_fifo_stream(fifo, read_mem);
    VJ_CHECK(rep.status == ProdGxFifoStatus::Ok);
    VJ_CHECK(rep.bytes_consumed == fifo.size());
    VJ_CHECK(rep.cp_writes == 2u);
    VJ_CHECK(rep.xf_writes == 17u);
    VJ_CHECK(rep.bp_writes == 5u);
    VJ_CHECK(rep.display_list_calls == 2u);
    VJ_CHECK(rep.draw_batches_emitted == 2u);
    VJ_CHECK(rep.vertices_decoded == 6u);

    // Verify XF translation applied to vertex 0: (0,1,0) + (10,20,-5) = (10,21,-5)
    VJ_CHECK(pipe.vertices().size() == 6u);
    VJ_CHECK(std::abs(pipe.vertices()[0].pos[0] - 10.0f) < 1e-5f);
    VJ_CHECK(std::abs(pipe.vertices()[0].pos[1] - 21.0f) < 1e-5f);
    VJ_CHECK(std::abs(pipe.vertices()[0].pos[2] - (-5.0f)) < 1e-5f);
    VJ_CHECK(std::abs(pipe.vertices()[0].uv[0] - 0.5f) < 1e-5f);
    VJ_CHECK(pipe.vertices()[0].color[0] > 0.99f);

    // Verify 192B UBO parity on emitted draw batch
    VJ_CHECK(pipe.draw_batches().size() == 2u);
    const ProdGxUniformBlock192& ubo = pipe.draw_batches()[0].ubo;
    VJ_CHECK(std::abs(ubo.mvp_mtx[3] - 10.0f) < 1e-5f);
    VJ_CHECK(std::abs(ubo.mvp_mtx[7] - 20.0f) < 1e-5f);
    VJ_CHECK(std::abs(ubo.mvp_mtx[11] - (-5.0f)) < 1e-5f);
    VJ_CHECK(std::abs(ubo.alpha_z_params[0] - (128.0f / 255.0f)) < 1e-4f);
    VJ_CHECK(std::abs(ubo.fog_cel_params[0] - 1.0f) < 1e-5f);
    VJ_CHECK(std::abs(ubo.fog_cel_params[3] - 1.0f) < 1e-5f);

    // Verify TEV Shader Cache deduplication & HLSL/GLSL parity + keyword hygiene
    const ProdGxShaderCacheStats sc = pipe.shader_cache_stats();
    VJ_CHECK(sc.total_compiles == 2ull);
    VJ_CHECK(sc.cache_misses == 1ull);
    VJ_CHECK(sc.cache_hits == 1ull);
    VJ_CHECK(pipe.draw_batches()[0].shader_hash == pipe.draw_batches()[1].shader_hash);

    const ProdGxCompiledShader prog = pipe.compile_or_get_shader(pipe.current_shader_desc());
    VJ_CHECK(prog.from_cache);
    VJ_CHECK(prog.active_tev_stages == 3u);
    VJ_CHECK(prog.has_alpha_compare);
    VJ_CHECK(prog.has_fog);
    VJ_CHECK(prog.hlsl_source.find("cbuffer VjGxUbo192") != std::string::npos);
    VJ_CHECK(prog.glsl_source.find("uniform VjGxUbo192") != std::string::npos);
    VJ_CHECK(prog.hlsl_source.find("discard;") != std::string::npos);

    // Strict HLSL keyword hygiene check (zero pass/in/out/sample)
    std::string bad_tok{};
    VJ_CHECK(!VjProdGxFifoHardwarePipeline::find_forbidden_hlsl_keyword(prog.hlsl_source, bad_tok));
    VJ_CHECK(VjProdGxFifoHardwarePipeline::find_forbidden_hlsl_keyword("float sample = 1.0;", bad_tok) && bad_tok == "sample");
    VJ_CHECK(VjProdGxFifoHardwarePipeline::find_forbidden_hlsl_keyword("float pass = 0.0;", bad_tok) && bad_tok == "pass");
    VJ_CHECK(VjProdGxFifoHardwarePipeline::find_forbidden_hlsl_keyword("void f(in float x, out float y);", bad_tok));

    // 4. PE Z-Compare, Dual Alpha Compare & Blend verification
    const ProdGxPeState& pe = pipe.pe_state();
    const ProdGxPixel dst_px{20u, 40u, 60u, 255u, 1000u};
    const ProdGxPixel fail_alpha_px{200u, 200u, 200u, 100u, 500u}; // alpha 100 < 128 -> fails
    const ProdGxPixelEvalResult r_fail_a = VjProdGxFifoHardwarePipeline::evaluate_pe_pixel(pe, fail_alpha_px, dst_px);
    VJ_CHECK(!r_fail_a.passed_alpha && !r_fail_a.wrote_color && !r_fail_a.wrote_z);

    const ProdGxPixel fail_z_px{200u, 200u, 200u, 255u, 1500u}; // z 1500 > 1000 -> fails LEqual
    const ProdGxPixelEvalResult r_fail_z = VjProdGxFifoHardwarePipeline::evaluate_pe_pixel(pe, fail_z_px, dst_px);
    VJ_CHECK(!r_fail_z.passed_z && !r_fail_z.wrote_color && !r_fail_z.wrote_z);

    const ProdGxPixel ok_px{200u, 100u, 50u, 128u, 800u}; // passes both Z and Alpha, blends ~50%
    const ProdGxPixelEvalResult r_ok = VjProdGxFifoHardwarePipeline::evaluate_pe_pixel(pe, ok_px, dst_px);
    VJ_CHECK(r_ok.passed_z && r_ok.passed_alpha && r_ok.wrote_color && r_ok.wrote_z);
    VJ_CHECK(r_ok.out_pixel.z24 == 800u);
    VJ_CHECK(r_ok.out_pixel.r > 100u && r_ok.out_pixel.r < 120u);

    // 5. Negative FIFO tests: recursive Display List depth overflow & truncated packet
    std::vector<uint8_t> self_dl{};
    self_dl.push_back(0x40u);
    push_be32(self_dl, kDlAddr + 0x100u);
    push_be32(self_dl, 9u);
    auto self_mem = [&](uint32_t addr, uint8_t* dst, std::size_t len) -> bool {
        if (addr == kDlAddr + 0x100u && len == self_dl.size()) {
            std::memcpy(dst, self_dl.data(), len);
            return true;
        }
        return false;
    };
    const ProdGxFifoReport depth_rep = pipe.process_fifo_stream(self_dl, self_mem);
    VJ_CHECK(depth_rep.status == ProdGxFifoStatus::MaxDlDepthExceeded);

    const std::vector<uint8_t> trunc_pkt = {0x61u, 0x40u, 0x00u}; // BP truncated (needs 4 bytes)
    VJ_CHECK(pipe.process_fifo_stream(trunc_pkt).status == ProdGxFifoStatus::TruncatedPacket);

    std::cout << "test_prod_gx_fifo_hardware_pipeline: passed=" << g_assertions_passed
              << " failed=" << g_assertions_failed << "\n";
    return (g_assertions_failed == 0 && g_assertions_passed >= 30) ? 0 : 1;
}
