#include "vj_lzs_rle_codecs.hpp"

#include <array>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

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

std::vector<uint8_t> make_mixed_corpus() {
    std::vector<uint8_t> data;
    // Long repeated run (exercises 3-byte Yaz0 length >= 18 and PackBits RLE)
    data.insert(data.end(), 64u, 0xAAu);
    // Patterned sequence (exercises overlapping LZ back-references)
    const std::string pat = "VIEWTIFUL_JOE_CLEANROOM_CODEC_TEST_";
    for (int i = 0; i < 12; ++i) {
        data.insert(data.end(), pat.begin(), pat.end());
    }
    // High-entropy pseudo-random tail (exercises literal runs)
    uint32_t x = 0x13579BDFu;
    for (int i = 0; i < 192; ++i) {
        x ^= (x << 13u);
        x ^= (x >> 17u);
        x ^= (x << 5u);
        data.push_back(static_cast<uint8_t>(x & 0xFFu));
    }
    return data;
}

void test_crc32_known_vector() {
    using namespace vj::runtime;
    // Standard IEEE 802.3 CRC32 check value for ASCII "123456789" == 0xCBF43926
    const std::array<uint8_t, 9u> vec = { '1', '2', '3', '4', '5', '6', '7', '8', '9' };
    VJ_CHECK(compute_crc32(vec) == 0xCBF43926u);
    VJ_CHECK(verify_crc32(vec, 0xCBF43926u));
    VJ_CHECK(!verify_crc32(vec, 0x12345678u));
}

void test_yaz0_roundtrip_and_safety() {
    using namespace vj::runtime;

    const auto corpus   = make_mixed_corpus();
    const uint32_t crc0 = compute_crc32(corpus);

    const auto enc = encode_yaz0(corpus);
    VJ_CHECK(enc.ok);
    VJ_CHECK(detect_codec_format(enc.data) == CodecFormat::Yaz0);
    VJ_CHECK(enc.data.size() < corpus.size());

    const auto dec = decode_yaz0(enc.data);
    VJ_CHECK(dec.ok);
    VJ_CHECK(dec.data == corpus);
    VJ_CHECK(dec.crc32 == crc0);

    // Empty payload roundtrip
    const auto enc_empty = encode_yaz0({});
    VJ_CHECK(enc_empty.ok);
    const auto dec_empty = decode_yaz0(enc_empty.data);
    VJ_CHECK(dec_empty.ok && dec_empty.data.empty());

    // Anti-OOM cap check
    const auto oom = decode_yaz0(enc.data, CodecLimits{ 32u });
    VJ_CHECK(!oom.ok && oom.error == CodecError::OutputLimitExceeded);

    // Truncated stream check
    std::vector<uint8_t> trunc(enc.data.begin(), enc.data.begin() + 20);
    const auto bad_trunc = decode_yaz0(trunc);
    VJ_CHECK(!bad_trunc.ok && bad_trunc.error == CodecError::TruncatedInput);

    // Invalid back-reference before start of output
    std::vector<uint8_t> bad_ref = {
        'Y', 'a', 'z', '0', 0x00u, 0x00u, 0x00u, 0x10u,
        0, 0, 0, 0, 0, 0, 0, 0,
        0x00u, // all 8 tokens are back-references on empty output
        0x10u, 0x05u
    };
    const auto ref_res = decode_yaz0(bad_ref);
    VJ_CHECK(!ref_res.ok && ref_res.error == CodecError::InvalidBackRef);
}

void test_lzss10_roundtrip_and_safety() {
    using namespace vj::runtime;

    const auto corpus   = make_mixed_corpus();
    const uint32_t crc0 = compute_crc32(corpus);

    const auto enc = encode_lzss10(corpus);
    VJ_CHECK(enc.ok);
    VJ_CHECK(detect_codec_format(enc.data) == CodecFormat::Lzss0x10);
    VJ_CHECK(enc.data.size() < corpus.size());

    const auto dec = decode_lzss10(enc.data);
    VJ_CHECK(dec.ok);
    VJ_CHECK(dec.data == corpus);
    VJ_CHECK(dec.crc32 == crc0);

    // Anti-OOM cap check
    const auto oom = decode_lzss10(enc.data, CodecLimits{ 16u });
    VJ_CHECK(!oom.ok && oom.error == CodecError::OutputLimitExceeded);

    // Truncated stream check
    std::vector<uint8_t> trunc(enc.data.begin(), enc.data.begin() + 6);
    const auto bad_trunc = decode_lzss10(trunc);
    VJ_CHECK(!bad_trunc.ok && bad_trunc.error == CodecError::TruncatedInput);

    // Bad magic header
    std::vector<uint8_t> bad_hdr = { 0x11u, 0x04u, 0x00u, 0x00u, 0x00u };
    VJ_CHECK(!decode_lzss10(bad_hdr).ok);
}

void test_packbits_rle_roundtrip_and_safety() {
    using namespace vj::runtime;

    const auto corpus = make_mixed_corpus();
    const auto enc    = encode_packbits_rle(corpus);
    VJ_CHECK(enc.ok);

    const auto dec = decode_packbits_rle(enc.data);
    VJ_CHECK(dec.ok);
    VJ_CHECK(dec.data == corpus);
    VJ_CHECK(dec.crc32 == compute_crc32(corpus));

    // PackBits NOP (0x80) must be skipped cleanly
    const std::vector<uint8_t> with_nop = { 0x80u, 0xFEu, 'Z', 0x80u }; // NOP, repeat 'Z' 3 times, NOP
    const auto dec_nop = decode_packbits_rle(with_nop);
    VJ_CHECK(dec_nop.ok && dec_nop.data.size() == 3u && dec_nop.data[0] == 'Z' && dec_nop.data[2] == 'Z');

    // Truncated literal run & anti-OOM cap
    const std::vector<uint8_t> trunc_lit = { 0x05u, 0x01u, 0x02u }; // promises 6 bytes, only 2 present
    const auto bad_lit = decode_packbits_rle(trunc_lit);
    VJ_CHECK(!bad_lit.ok && bad_lit.error == CodecError::TruncatedInput);

    const auto oom = decode_packbits_rle(enc.data, CodecLimits{ 32u });
    VJ_CHECK(!oom.ok && oom.error == CodecError::OutputLimitExceeded);
}

} // namespace

int main() {
    test_crc32_known_vector();
    test_yaz0_roundtrip_and_safety();
    test_lzss10_roundtrip_and_safety();
    test_packbits_rle_roundtrip_and_safety();

    std::cout << "test_lzs_rle_codecs: passed=" << g_passed
              << " failed=" << g_failed << "\n";
    return (g_failed == 0) ? 0 : 1;
}
