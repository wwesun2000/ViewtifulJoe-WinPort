#include "runtime/vj_tas_movie_dtm_codec.hpp"

#include <cstring>
#include <fstream>

namespace vj::runtime {

namespace {

void push_u16(std::vector<uint8_t>& b, uint16_t v) {
    b.push_back(static_cast<uint8_t>(v & 0xFFu));
    b.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
}

void push_u32(std::vector<uint8_t>& b, uint32_t v) {
    b.push_back(static_cast<uint8_t>(v & 0xFFu));
    b.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
    b.push_back(static_cast<uint8_t>((v >> 16u) & 0xFFu));
    b.push_back(static_cast<uint8_t>((v >> 24u) & 0xFFu));
}

void push_u64(std::vector<uint8_t>& b, uint64_t v) {
    for (int i = 0; i < 8; ++i) {
        b.push_back(static_cast<uint8_t>((v >> (i * 8)) & 0xFFull));
    }
}

[[nodiscard]] uint16_t read_u16(const uint8_t* p) noexcept {
    return static_cast<uint16_t>(static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8u));
}

[[nodiscard]] uint32_t read_u32(const uint8_t* p) noexcept {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8u) |
           (static_cast<uint32_t>(p[2]) << 16u) |
           (static_cast<uint32_t>(p[3]) << 24u);
}

[[nodiscard]] uint64_t read_u64(const uint8_t* p) noexcept {
    uint64_t v = 0ull;
    for (int i = 7; i >= 0; --i) {
        v = (v << 8u) | static_cast<uint64_t>(p[i]);
    }
    return v;
}

constexpr size_t kHeaderBytes = 36u;

} // namespace

uint32_t VjTasMovieDtmCodec::compute_crc32(std::span<const uint8_t> data) noexcept {
    uint32_t crc = 0xFFFFFFFFu;
    for (uint8_t byte : data) {
        crc ^= static_cast<uint32_t>(byte);
        for (int bit = 0; bit < 8; ++bit) {
            const uint32_t mask = (crc & 1u) ? 0xEDB88320u : 0u;
            crc = (crc >> 1u) ^ mask;
        }
    }
    return ~crc;
}

std::vector<uint8_t> VjTasMovieDtmCodec::serialize(
    const TasDtmMovie& movie,
    uint32_t* out_rle_runs
) {
    // RLE-encode consecutive identical controller frames
    struct RleRun {
        uint16_t count = 0u;
        TasDtmPadFrame frame{};
    };
    std::vector<RleRun> runs;
    for (const auto& f : movie.frames) {
        if (!runs.empty() && runs.back().frame == f && runs.back().count < 0xFFFFu) {
            runs.back().count = static_cast<uint16_t>(runs.back().count + 1u);
        } else {
            runs.push_back(RleRun{1u, f});
        }
    }
    if (out_rle_runs != nullptr) {
        *out_rle_runs = static_cast<uint32_t>(runs.size());
    }

    std::vector<uint8_t> payload;
    payload.reserve(runs.size() * 10u + movie.canaries.size() * 8u);
    for (const auto& r : runs) {
        push_u16(payload, r.count);
        push_u16(payload, r.frame.buttons);
        payload.push_back(static_cast<uint8_t>(r.frame.stick_x));
        payload.push_back(static_cast<uint8_t>(r.frame.stick_y));
        payload.push_back(static_cast<uint8_t>(r.frame.c_stick_x));
        payload.push_back(static_cast<uint8_t>(r.frame.c_stick_y));
        payload.push_back(r.frame.trigger_l);
        payload.push_back(r.frame.trigger_r);
    }
    for (const auto& c : movie.canaries) {
        push_u32(payload, c.frame_index);
        push_u32(payload, c.mem1_crc32);
    }

    const uint32_t payload_crc = compute_crc32(payload);

    std::vector<uint8_t> out;
    out.reserve(kHeaderBytes + payload.size());
    push_u32(out, kTasDtmMagic);
    push_u16(out, kTasDtmVersion);
    // 6-byte fixed game ID field
    for (size_t i = 0u; i < 6u; ++i) {
        out.push_back(i < movie.game_id.size() ? static_cast<uint8_t>(movie.game_id[i]) : uint8_t{0u});
    }
    push_u64(out, movie.start_seed);
    push_u32(out, static_cast<uint32_t>(movie.frames.size()));
    push_u32(out, static_cast<uint32_t>(runs.size()));
    push_u32(out, static_cast<uint32_t>(movie.canaries.size()));
    push_u32(out, payload_crc);
    out.insert(out.end(), payload.begin(), payload.end());
    return out;
}

TasDtmDecodeResult VjTasMovieDtmCodec::deserialize(
    std::span<const uint8_t> bytes,
    const std::string& expected_game_id
) {
    TasDtmDecodeResult res{};
    if (bytes.size() < kHeaderBytes) {
        res.status = TasDtmStatus::BufferTooSmall;
        return res;
    }

    const uint8_t* p = bytes.data();
    if (read_u32(p + 0u) != kTasDtmMagic) {
        res.status = TasDtmStatus::InvalidMagic;
        return res;
    }
    if (read_u16(p + 4u) != kTasDtmVersion) {
        res.status = TasDtmStatus::UnsupportedVersion;
        return res;
    }

    size_t gid_len = 0u;
    while (gid_len < 6u && p[6u + gid_len] != 0u) {
        ++gid_len;
    }
    res.movie.game_id.assign(reinterpret_cast<const char*>(p + 6u), gid_len);
    if (!expected_game_id.empty() && res.movie.game_id != expected_game_id) {
        res.status = TasDtmStatus::GameIdMismatch;
        return res;
    }

    res.movie.start_seed = read_u64(p + 12u);
    const uint32_t frame_count = read_u32(p + 20u);
    const uint32_t run_count = read_u32(p + 24u);
    const uint32_t canary_count = read_u32(p + 28u);
    const uint32_t stored_crc = read_u32(p + 32u);
    res.rle_run_count = run_count;

    const uint64_t expected_payload = static_cast<uint64_t>(run_count) * 10ull +
                                      static_cast<uint64_t>(canary_count) * 8ull;
    if (kHeaderBytes + expected_payload != bytes.size()) {
        res.status = TasDtmStatus::CorruptPayload;
        return res;
    }

    const auto payload = bytes.subspan(kHeaderBytes);
    if (compute_crc32(payload) != stored_crc) {
        res.status = TasDtmStatus::ChecksumMismatch;
        return res;
    }

    res.movie.frames.reserve(frame_count);
    size_t cursor = 0u;
    for (uint32_t i = 0u; i < run_count; ++i) {
        const uint16_t rep = read_u16(payload.data() + cursor);
        TasDtmPadFrame f{};
        f.buttons   = read_u16(payload.data() + cursor + 2u);
        f.stick_x   = static_cast<int8_t>(payload[cursor + 4u]);
        f.stick_y   = static_cast<int8_t>(payload[cursor + 5u]);
        f.c_stick_x = static_cast<int8_t>(payload[cursor + 6u]);
        f.c_stick_y = static_cast<int8_t>(payload[cursor + 7u]);
        f.trigger_l = payload[cursor + 8u];
        f.trigger_r = payload[cursor + 9u];
        cursor += 10u;

        if (rep == 0u || res.movie.frames.size() + rep > frame_count) {
            res.status = TasDtmStatus::CorruptPayload;
            return res;
        }
        for (uint16_t k = 0u; k < rep; ++k) {
            res.movie.frames.push_back(f);
        }
    }
    if (res.movie.frames.size() != frame_count) {
        res.status = TasDtmStatus::CorruptPayload;
        return res;
    }

    res.movie.canaries.reserve(canary_count);
    for (uint32_t i = 0u; i < canary_count; ++i) {
        TasDtmCanary c{};
        c.frame_index = read_u32(payload.data() + cursor);
        c.mem1_crc32 = read_u32(payload.data() + cursor + 4u);
        cursor += 8u;
        res.movie.canaries.push_back(c);
    }

    res.status = TasDtmStatus::Ok;
    return res;
}

TasDtmStatus VjTasMovieDtmCodec::save_to_file(
    const std::filesystem::path& path,
    const TasDtmMovie& movie
) {
    const auto bytes = serialize(movie);
    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) {
        return TasDtmStatus::FileIoError;
    }
    ofs.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    const bool good = ofs.good();
    ofs.close();
    return good ? TasDtmStatus::Ok : TasDtmStatus::FileIoError;
}

TasDtmDecodeResult VjTasMovieDtmCodec::load_from_file(
    const std::filesystem::path& path,
    const std::string& expected_game_id
) {
    TasDtmDecodeResult res{};
    std::ifstream ifs(path, std::ios::binary | std::ios::ate);
    if (!ifs.is_open()) {
        res.status = TasDtmStatus::FileIoError;
        return res;
    }
    const auto end_pos = ifs.tellg();
    if (end_pos < 0) {
        ifs.close();
        res.status = TasDtmStatus::FileIoError;
        return res;
    }
    std::vector<uint8_t> buf(static_cast<size_t>(end_pos));
    ifs.seekg(0, std::ios::beg);
    if (!buf.empty()) {
        ifs.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
    }
    const bool ok = ifs.good() || ifs.eof();
    ifs.close();
    if (!ok) {
        res.status = TasDtmStatus::FileIoError;
        return res;
    }
    return deserialize(buf, expected_game_id);
}

TasDtmCanaryCheck VjTasMovieDtmCodec::verify_canary(
    const TasDtmMovie& movie,
    uint32_t frame_index,
    uint32_t actual_mem1_crc32
) noexcept {
    TasDtmCanaryCheck chk{};
    chk.frame_index = frame_index;
    chk.actual_crc32 = actual_mem1_crc32;
    for (const auto& c : movie.canaries) {
        if (c.frame_index == frame_index) {
            chk.has_canary = true;
            chk.expected_crc32 = c.mem1_crc32;
            chk.matched = (c.mem1_crc32 == actual_mem1_crc32);
            return chk;
        }
    }
    chk.has_canary = false;
    chk.matched = true;
    return chk;
}

} // namespace vj::runtime
