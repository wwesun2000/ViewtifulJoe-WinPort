#include "runtime/vj_tas_movie_dtm_codec.hpp"

#include <cstdint>
#include <filesystem>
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

void test_500_frame_rle_roundtrip_and_file_io() {
    using namespace vj::runtime;

    // Known IEEE 802.3 CRC32 check ("123456789" -> 0xCBF43926)
    const uint8_t digits[9] = {'1','2','3','4','5','6','7','8','9'};
    CHECK(VjTasMovieDtmCodec::compute_crc32(digits) == 0xCBF43926u);

    TasDtmMovie mv{};
    mv.game_id = "GVFJ08";
    mv.start_seed = 0x1122334455667788ull;

    // 500 frames: 200 neutral, 150 Slow+Right+Punch, 100 Jump, 50 MachSpeed
    const TasDtmPadFrame f_idle{0x0000u, 0, 0, 0, 0, 0u, 0u};
    const TasDtmPadFrame f_slow{0x0101u, 100, -10, 0, 0, 220u, 0u};
    const TasDtmPadFrame f_jump{0x0200u, 0, 90, 0, 0, 0u, 0u};
    const TasDtmPadFrame f_mach{0x0400u, 127, 0, 20, -20, 0u, 255u};

    mv.frames.insert(mv.frames.end(), 200u, f_idle);
    mv.frames.insert(mv.frames.end(), 150u, f_slow);
    mv.frames.insert(mv.frames.end(), 100u, f_jump);
    mv.frames.insert(mv.frames.end(), 50u, f_mach);
    CHECK(mv.frames.size() == 500u);

    mv.canaries.push_back(TasDtmCanary{100u, 0x12345678u});
    mv.canaries.push_back(TasDtmCanary{250u, 0x9ABCDEF0u});
    mv.canaries.push_back(TasDtmCanary{499u, 0xCAFEBABEu});

    uint32_t run_count = 0u;
    const auto bin = VjTasMovieDtmCodec::serialize(mv, &run_count);
    CHECK(run_count == 4u);
    // Massive RLE compression: 500 frames (4000B raw) compressed to < 120 bytes!
    CHECK(bin.size() < 120u);

    const auto dec = VjTasMovieDtmCodec::deserialize(bin, "GVFJ08");
    CHECK(dec.status == TasDtmStatus::Ok);
    CHECK(dec.rle_run_count == 4u);
    CHECK(dec.movie.game_id == "GVFJ08");
    CHECK(dec.movie.start_seed == 0x1122334455667788ull);
    CHECK(dec.movie.frames.size() == 500u);
    CHECK(dec.movie.frames[0] == f_idle);
    CHECK(dec.movie.frames[199] == f_idle);
    CHECK(dec.movie.frames[200] == f_slow);
    CHECK(dec.movie.frames[349] == f_slow);
    CHECK(dec.movie.frames[350] == f_jump);
    CHECK(dec.movie.frames[499] == f_mach);
    CHECK(dec.movie.canaries.size() == 3u);

    // Game-ID mismatch rejected
    const auto mismatch = VjTasMovieDtmCodec::deserialize(bin, "GVFE08");
    CHECK(mismatch.status == TasDtmStatus::GameIdMismatch);

    // Corrupted payload triggers checksum mismatch
    auto corrupted = bin;
    corrupted.back() ^= 0x55u;
    CHECK(VjTasMovieDtmCodec::deserialize(corrupted).status == TasDtmStatus::ChecksumMismatch);

    // Bad magic rejected
    auto bad_magic = bin;
    bad_magic[0] ^= 0xFFu;
    CHECK(VjTasMovieDtmCodec::deserialize(bad_magic).status == TasDtmStatus::InvalidMagic);

    // Desync canary verification
    const auto ok_c = VjTasMovieDtmCodec::verify_canary(dec.movie, 250u, 0x9ABCDEF0u);
    CHECK(ok_c.has_canary && ok_c.matched);

    const auto desync_c = VjTasMovieDtmCodec::verify_canary(dec.movie, 250u, 0xDEADBEEFu);
    CHECK(desync_c.has_canary && !desync_c.matched && desync_c.expected_crc32 == 0x9ABCDEF0u);

    const auto none_c = VjTasMovieDtmCodec::verify_canary(dec.movie, 123u, 0u);
    CHECK(!none_c.has_canary && none_c.matched);

    // Disk save/load roundtrip with explicit cleanup
    const auto tmp_path = std::filesystem::temp_directory_path() / "vj_test_tas_movie_500.vjtm";
    CHECK(VjTasMovieDtmCodec::save_to_file(tmp_path, mv) == TasDtmStatus::Ok);
    const auto from_disk = VjTasMovieDtmCodec::load_from_file(tmp_path, "GVFJ08");
    CHECK(from_disk.status == TasDtmStatus::Ok);
    CHECK(from_disk.movie.frames.size() == 500u);
    CHECK(from_disk.movie.frames[450] == f_mach);

    std::error_code ec;
    std::filesystem::remove(tmp_path, ec);
    CHECK(!std::filesystem::exists(tmp_path, ec));
}

} // namespace

int main() {
    test_500_frame_rle_roundtrip_and_file_io();

    std::cout << "VjTasMovieDtmCodec tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
