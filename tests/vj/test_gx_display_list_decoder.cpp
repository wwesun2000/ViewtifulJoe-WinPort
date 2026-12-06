#include "runtime/vj_gx_display_list_decoder.hpp"

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <unordered_map>
#include <vector>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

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

void push_f32_be(std::vector<uint8_t>& buf, float f) {
    push_be32(buf, std::bit_cast<uint32_t>(f));
}

void test_indexed_vat_and_nested_display_lists() {
    using namespace vj::runtime;
    VjGxDisplayListDecoder dec(3u);
    dec.reserve_buffers(64u, 8u);

    // Build synthetic memory regions (base 0x00100000: vertex arrays, 0x00200000: inner DL, 0x00210000: outer DL)
    std::unordered_map<uint32_t, std::vector<uint8_t>> mem_regions;

    // Position array: S16 XYZ with frac_bits=4 (value = raw / 16.0f)
    std::vector<uint8_t> pos_arr;
    push_be16(pos_arr, static_cast<uint16_t>(int16_t{16}));  // 1.0
    push_be16(pos_arr, static_cast<uint16_t>(int16_t{-32})); // -2.0
    push_be16(pos_arr, static_cast<uint16_t>(int16_t{48}));  // 3.0
    push_be16(pos_arr, static_cast<uint16_t>(int16_t{64}));  // 4.0
    push_be16(pos_arr, static_cast<uint16_t>(int16_t{80}));  // 5.0
    push_be16(pos_arr, static_cast<uint16_t>(int16_t{-16})); // -1.0
    mem_regions[0x00100000u] = pos_arr;

    // Color array: RGBA8
    std::vector<uint8_t> clr_arr;
    push_be32(clr_arr, 0xFF2244EEu);
    push_be32(clr_arr, 0x11CC88FFu);
    mem_regions[0x00110000u] = clr_arr;

    // Inner DL at 0x00200000: draw 2-vertex primitive on VAT 2
    std::vector<uint8_t> inner_dl;
    inner_dl.push_back(0x00u); // NOP
    inner_dl.push_back(0x90u | 2u); // GX_TRIANGLES | VAT2
    push_be16(inner_dl, 2u);
    // Vertex 0: pos idx16=0, clr idx8=0, tex direct F32 (0.25, 0.75)
    push_be16(inner_dl, 0u);
    inner_dl.push_back(0u);
    push_f32_be(inner_dl, 0.25f);
    push_f32_be(inner_dl, 0.75f);
    // Vertex 1: pos idx16=1, clr idx8=1, tex direct F32 (1.0, 0.0)
    push_be16(inner_dl, 1u);
    inner_dl.push_back(1u);
    push_f32_be(inner_dl, 1.0f);
    push_f32_be(inner_dl, 0.0f);
    mem_regions[0x00200000u] = inner_dl;

    // Outer DL at 0x00210000: calls inner DL
    std::vector<uint8_t> outer_dl;
    outer_dl.push_back(0x61u); // BP reg write (5 bytes)
    push_be32(outer_dl, 0x12345678u);
    outer_dl.push_back(0x40u); // GXCallDisplayList
    push_be32(outer_dl, 0x00200000u);
    push_be32(outer_dl, static_cast<uint32_t>(inner_dl.size()));
    mem_regions[0x00210000u] = outer_dl;

    auto read_mem = [&](uint32_t addr, uint8_t* dst, size_t len) -> bool {
        for (const auto& [base, data] : mem_regions) {
            if (addr >= base && (addr - base) + len <= data.size()) {
                std::memcpy(dst, data.data() + (addr - base), len);
                return true;
            }
        }
        return false;
    };

    GxDlVcdState vcd{};
    vcd.pos = GxDlAttrMode::Index16;
    vcd.clr0 = GxDlAttrMode::Index8;
    vcd.tex0 = GxDlAttrMode::Direct;
    dec.set_vcd(vcd);

    GxDlVatEntry vat2{};
    vat2.pos = GxDlAttrFormat{3u, GxDlCompType::S16, 4u};
    vat2.clr0 = GxDlAttrFormat{4u, GxDlCompType::U8, 0u};
    vat2.tex0 = GxDlAttrFormat{2u, GxDlCompType::F32, 0u};
    CHECK(dec.set_vat(2u, vat2));
    CHECK(!dec.set_vat(8u, vat2));

    dec.set_pos_array(GxDlArrayBinding{0x00100000u, 6u});
    dec.set_clr0_array(GxDlArrayBinding{0x00110000u, 4u});

    // Top-level FIFO calls outer DL
    std::vector<uint8_t> fifo;
    fifo.push_back(0x40u);
    push_be32(fifo, 0x00210000u);
    push_be32(fifo, static_cast<uint32_t>(outer_dl.size()));

    const auto res = dec.decode(fifo, read_mem);
    CHECK(res.status == GxDlDecodeStatus::Ok);
    CHECK(res.bytes_consumed == fifo.size());
    CHECK(res.display_lists_invoked == 2u);
    CHECK(res.max_depth_reached == 2u);
    CHECK(res.nop_count == 1u);
    CHECK(res.reg_writes_skipped == 1u);
    CHECK(dec.batches().size() == 1u);
    CHECK(dec.batches()[0].primitive_opcode == 0x90u);
    CHECK(dec.batches()[0].vat_index == 2u);
    CHECK(dec.vertices().size() == 2u);

    const auto& v0 = dec.vertices()[0];
    const auto& v1 = dec.vertices()[1];
    CHECK(std::fabs(v0.px - 1.0f) < 1e-5f && std::fabs(v0.py - (-2.0f)) < 1e-5f && std::fabs(v0.pz - 3.0f) < 1e-5f);
    CHECK(v0.rgba == 0xFF2244EEu);
    CHECK(std::fabs(v0.u0 - 0.25f) < 1e-5f && std::fabs(v0.v0 - 0.75f) < 1e-5f);
    CHECK(std::fabs(v1.px - 4.0f) < 1e-5f && std::fabs(v1.py - 5.0f) < 1e-5f && std::fabs(v1.pz - (-1.0f)) < 1e-5f);
    CHECK(v1.rgba == 0x11CC88FFu);
}

void test_recursion_limit_and_truncated_fifo_recovery() {
    using namespace vj::runtime;
    VjGxDisplayListDecoder dec(2u);

    // Self-recursive DL at 0x00300000
    std::vector<uint8_t> cycle_dl;
    cycle_dl.push_back(0x40u);
    push_be32(cycle_dl, 0x00300000u);
    push_be32(cycle_dl, 9u);

    auto read_cycle = [&](uint32_t addr, uint8_t* dst, size_t len) -> bool {
        if (addr == 0x00300000u && len == cycle_dl.size()) {
            std::memcpy(dst, cycle_dl.data(), len);
            return true;
        }
        return false;
    };

    const auto rec_res = dec.decode(cycle_dl, read_cycle);
    CHECK(rec_res.status == GxDlDecodeStatus::MaxDepthExceeded);
    CHECK(rec_res.max_depth_reached == 2u);

    // Truncated FIFO recovery: valid NOP + CP write (7 bytes) followed by partial primitive command
    GxDlVcdState vcd{};
    vcd.pos = GxDlAttrMode::Direct;
    dec.set_vcd(vcd);
    GxDlVatEntry vat0{};
    vat0.pos = GxDlAttrFormat{3u, GxDlCompType::F32, 0u};
    CHECK(dec.set_vat(0u, vat0));

    std::vector<uint8_t> partial_fifo;
    partial_fifo.push_back(0x00u); // 1 byte NOP
    partial_fifo.push_back(0x08u); // 6 bytes CP reg write
    partial_fifo.push_back(0x50u);
    push_be32(partial_fifo, 0x00000001u);
    // Start of a 1-vertex primitive (needs 3 + 12 = 15 bytes), provide only 5 bytes
    partial_fifo.push_back(0x98u);
    push_be16(partial_fifo, 1u);
    partial_fifo.push_back(0x3Fu);
    partial_fifo.push_back(0x80u);

    const auto trunc_res = dec.decode(partial_fifo, nullptr);
    CHECK(trunc_res.status == GxDlDecodeStatus::TruncatedCommand);
    CHECK(trunc_res.bytes_consumed == 7u); // cleanly stopped right before the partial command
    CHECK(trunc_res.nop_count == 1u);
    CHECK(trunc_res.reg_writes_skipped == 1u);
    CHECK(dec.vertices().empty());

    // Complete the remaining bytes and decode from bytes_consumed
    std::vector<uint8_t> remainder;
    remainder.push_back(0x98u);
    push_be16(remainder, 1u);
    push_f32_be(remainder, 7.5f);
    push_f32_be(remainder, -2.5f);
    push_f32_be(remainder, 0.5f);

    const auto full_res = dec.decode(remainder, nullptr);
    CHECK(full_res.status == GxDlDecodeStatus::Ok);
    CHECK(full_res.bytes_consumed == remainder.size());
    CHECK(dec.vertices().size() == 1u);
    CHECK(std::fabs(dec.vertices()[0].px - 7.5f) < 1e-5f);
    CHECK(std::fabs(dec.vertices()[0].py - (-2.5f)) < 1e-5f);
    CHECK(std::fabs(dec.vertices()[0].pz - 0.5f) < 1e-5f);
}

} // namespace

int main() {
    test_indexed_vat_and_nested_display_lists();
    test_recursion_limit_and_truncated_fifo_recovery();

    std::cout << "VjGxDisplayListDecoder tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
