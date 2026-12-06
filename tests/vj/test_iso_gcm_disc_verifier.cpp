#include "runtime/vj_iso_gcm_disc_verifier.hpp"

#include <cstring>
#include <iostream>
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

void write_be32(std::vector<uint8_t>& b, size_t off, uint32_t v) {
    b[off + 0u] = static_cast<uint8_t>((v >> 24u) & 0xFFu);
    b[off + 1u] = static_cast<uint8_t>((v >> 16u) & 0xFFu);
    b[off + 2u] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
    b[off + 3u] = static_cast<uint8_t>(v & 0xFFu);
}

void write_le32(std::vector<uint8_t>& b, size_t off, uint32_t v) {
    b[off + 0u] = static_cast<uint8_t>(v & 0xFFu);
    b[off + 1u] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
    b[off + 2u] = static_cast<uint8_t>((v >> 16u) & 0xFFu);
    b[off + 3u] = static_cast<uint8_t>((v >> 24u) & 0xFFu);
}

std::vector<uint8_t> make_synthetic_iso(const char* game_id, uint32_t dol_off, uint32_t fst_off, uint32_t fst_sz) {
    std::vector<uint8_t> iso(0x8000u, uint8_t{0u});
    std::memcpy(iso.data(), game_id, 6u);
    iso[6] = 0u;
    iso[7] = 1u;
    write_be32(iso, 0x001Cu, vj::runtime::kIsoVerGcMagic);
    const char* title = "Synthetic Action Title";
    std::memcpy(iso.data() + 0x0020u, title, std::strlen(title));
    write_be32(iso, 0x0420u, dol_off);
    write_be32(iso, 0x0424u, fst_off);
    write_be32(iso, 0x0428u, fst_sz);
    write_be32(iso, 0x042Cu, fst_sz);
    // Apploader header at 0x2440
    const char* date = "2003/06/26";
    std::memcpy(iso.data() + 0x2440u, date, std::strlen(date));
    write_be32(iso, 0x2450u, 0x01200000u);
    write_be32(iso, 0x2454u, 0x0400u);
    write_be32(iso, 0x2458u, 0x0100u);
    return iso;
}

void test_raw_iso_verification_and_sha256() {
    using namespace vj::runtime;

    // Known SHA-256 test vector ("abc")
    const uint8_t abc[3] = {'a', 'b', 'c'};
    CHECK(VjIsoGcmDiscVerifier::compute_sha256_hex(abc) ==
          "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");

    auto iso = make_synthetic_iso("GVFJ08", 0x3000u, 0x5000u, 0x1000u);
    const auto rep = VjIsoGcmDiscVerifier::verify_raw_iso(iso);
    CHECK(rep.status == IsoVerStatus::Ok);
    CHECK(!rep.is_ciso);
    CHECK(rep.game_id == "GVFJ08");
    CHECK(rep.region == IsoVerRegion::NtscJ);
    CHECK(rep.is_known_vj_disc);
    CHECK(rep.revision == 1u);
    CHECK(rep.title == "Synthetic Action Title");
    CHECK(rep.dol_offset == 0x3000u);
    CHECK(rep.fst_offset == 0x5000u && rep.fst_size == 0x1000u);
    CHECK(rep.apploader.present && rep.apploader.build_date == "2003/06/26");
    CHECK(rep.apploader.code_size == 0x0400u && rep.apploader.trailer_size == 0x0100u);
    CHECK(rep.header_fnv1a64 != 0ull);
    CHECK(rep.header_sha256_hex.size() == 64u);

    // Region classification for US / EU
    CHECK(VjIsoGcmDiscVerifier::classify_region("GVFE08") == IsoVerRegion::NtscU);
    CHECK(VjIsoGcmDiscVerifier::classify_region("GVFP08") == IsoVerRegion::PalE);
    CHECK(VjIsoGcmDiscVerifier::is_supported_vj_game_id("GVFE08"));
    CHECK(!VjIsoGcmDiscVerifier::is_supported_vj_game_id("XXXX00"));

    // Corrupted GC magic rejected
    auto bad_magic = iso;
    write_be32(bad_magic, 0x001Cu, 0xDEADBEEFu);
    CHECK(VjIsoGcmDiscVerifier::verify_raw_iso(bad_magic).status == IsoVerStatus::InvalidGcMagic);

    // Out-of-bounds DOL offset rejected
    auto bad_dol = make_synthetic_iso("GVFE08", 0x90000u, 0x5000u, 0x1000u);
    CHECK(VjIsoGcmDiscVerifier::verify_raw_iso(bad_dol).status == IsoVerStatus::OutOfBoundsDolOffset);

    // Out-of-bounds FST range rejected
    auto bad_fst = make_synthetic_iso("GVFP08", 0x3000u, 0x7800u, 0x2000u);
    CHECK(VjIsoGcmDiscVerifier::verify_raw_iso(bad_fst).status == IsoVerStatus::OutOfBoundsFstRange);
}

void test_ciso_block_map_and_container() {
    using namespace vj::runtime;
    constexpr uint32_t kBlkSize = 0x8000u; // 32 KB blocks
    std::vector<uint8_t> ciso(kIsoVerCisoHeaderBytes + kBlkSize * 2u, uint8_t{0u});
    std::memcpy(ciso.data(), "CISO", 4u);
    write_le32(ciso, 4u, kBlkSize);
    // Present logical blocks: 0 and 2 (block 1 is sparse zero!)
    ciso[8u + 0u] = 1u;
    ciso[8u + 1u] = 0u;
    ciso[8u + 2u] = 1u;

    auto blk0_iso = make_synthetic_iso("GVFE08", 0x3000u, 0x10000u, 0x1000u);
    std::memcpy(ciso.data() + kIsoVerCisoHeaderBytes, blk0_iso.data(), blk0_iso.size());

    const auto m0 = VjIsoGcmDiscVerifier::translate_ciso_offset(
        std::span<const uint8_t>(ciso.data(), kIsoVerCisoHeaderBytes), 0x100ull);
    CHECK(m0.ok && !m0.is_sparse_zero && m0.physical_offset == kIsoVerCisoHeaderBytes + 0x100ull);

    const auto m1 = VjIsoGcmDiscVerifier::translate_ciso_offset(
        std::span<const uint8_t>(ciso.data(), kIsoVerCisoHeaderBytes), kBlkSize + 0x20ull);
    CHECK(m1.ok && m1.is_sparse_zero && m1.block_index == 1u);

    const auto m2 = VjIsoGcmDiscVerifier::translate_ciso_offset(
        std::span<const uint8_t>(ciso.data(), kIsoVerCisoHeaderBytes), 2ull * kBlkSize + 0x40ull);
    CHECK(m2.ok && !m2.is_sparse_zero && m2.physical_offset == kIsoVerCisoHeaderBytes + kBlkSize + 0x40ull);

    const auto crep = VjIsoGcmDiscVerifier::verify_ciso_container(ciso);
    CHECK(crep.status == IsoVerStatus::Ok);
    CHECK(crep.is_ciso && crep.ciso_block_size == kBlkSize && crep.ciso_present_blocks == 2u);
    CHECK(crep.game_id == "GVFE08" && crep.region == IsoVerRegion::NtscU);
}

} // namespace

int main() {
    test_raw_iso_verification_and_sha256();
    test_ciso_block_map_and_container();

    std::cout << "VjIsoGcmDiscVerifier tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
