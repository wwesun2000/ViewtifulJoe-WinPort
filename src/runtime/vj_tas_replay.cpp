#include "vj_tas_replay.hpp"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <cstring>
#include <limits>
#include <sstream>

namespace vj::runtime {

namespace {

constexpr size_t kVjRecFixedHeaderBytes = 34u; // Magic(4)+Ver(2)+Flags(2)+Hz(4)+Seed(4)+Total(4)+Runs(4)+GameId(8)+DescLen(2)
constexpr size_t kVjRecRunBytes         = 12u; // Repeat(4)+Btn(2)+L(1)+R(1)+SX(1)+SY(1)+CX(1)+CY(1)
constexpr size_t kVjRecFooterBytes      = 4u;  // CRC32(4)

inline void push_le16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
}

inline void push_le32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 16u) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 24u) & 0xFFu));
}

inline uint16_t read_le16(const uint8_t* p) noexcept {
    return static_cast<uint16_t>(static_cast<uint16_t>(p[0]) |
                                 (static_cast<uint16_t>(p[1]) << 8u));
}

inline uint32_t read_le32(const uint8_t* p) noexcept {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8u) |
           (static_cast<uint32_t>(p[2]) << 16u) |
           (static_cast<uint32_t>(p[3]) << 24u);
}

std::string trim_line(std::string_view sv) {
    size_t b = 0u;
    while (b < sv.size() && (sv[b] == ' ' || sv[b] == '\t' || sv[b] == '\r')) {
        ++b;
    }
    size_t e = sv.size();
    while (e > b && (sv[e - 1u] == ' ' || sv[e - 1u] == '\t' || sv[e - 1u] == '\r')) {
        --e;
    }
    return std::string(sv.substr(b, e - b));
}

} // namespace

uint32_t compute_tas_crc32(std::span<const uint8_t> data) noexcept {
    uint32_t crc = 0xFFFFFFFFu;
    for (uint8_t b : data) {
        crc ^= static_cast<uint32_t>(b);
        for (int bit = 0; bit < 8; ++bit) {
            const uint32_t mask = static_cast<uint32_t>(-(static_cast<int32_t>(crc & 1u)));
            crc = (crc >> 1u) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

std::vector<uint8_t> serialize_vjrec(const TasMovie& movie) {
    const uint16_t desc_len = static_cast<uint16_t>(std::min<size_t>(movie.meta.description.size(), 4096u));
    std::vector<uint8_t> out;
    out.reserve(kVjRecFixedHeaderBytes + desc_len + movie.runs.size() * kVjRecRunBytes + kVjRecFooterBytes);

    out.push_back('V');
    out.push_back('J');
    out.push_back('R');
    out.push_back('C');
    push_le16(out, kVjRecFormatVersion);
    push_le16(out, 0u);
    push_le32(out, movie.meta.video_hz_millihz);
    push_le32(out, movie.meta.seed);
    push_le32(out, movie.total_frames);
    push_le32(out, static_cast<uint32_t>(movie.runs.size()));

    for (size_t i = 0u; i < 8u; ++i) {
        out.push_back((i < movie.meta.game_id.size()) ? static_cast<uint8_t>(movie.meta.game_id[i]) : 0u);
    }
    push_le16(out, desc_len);
    for (uint16_t i = 0u; i < desc_len; ++i) {
        out.push_back(static_cast<uint8_t>(movie.meta.description[i]));
    }

    for (const auto& r : movie.runs) {
        push_le32(out, r.repeat_count);
        push_le16(out, r.input.buttons);
        out.push_back(r.input.l_trigger);
        out.push_back(r.input.r_trigger);
        out.push_back(static_cast<uint8_t>(r.input.stick_x));
        out.push_back(static_cast<uint8_t>(r.input.stick_y));
        out.push_back(static_cast<uint8_t>(r.input.c_x));
        out.push_back(static_cast<uint8_t>(r.input.c_y));
    }

    const uint32_t crc = compute_tas_crc32(out);
    push_le32(out, crc);
    return out;
}

TasCodecReport deserialize_vjrec(std::span<const uint8_t> raw_bytes, TasMovie& out_movie) {
    TasCodecReport rep{};
    out_movie = TasMovie{};

    if (raw_bytes.size() < kVjRecFixedHeaderBytes + kVjRecFooterBytes) {
        rep.message = "VJREC buffer smaller than minimum header + CRC32 footer";
        return rep;
    }
    if (raw_bytes[0] != 'V' || raw_bytes[1] != 'J' || raw_bytes[2] != 'R' || raw_bytes[3] != 'C') {
        rep.message = "Invalid VJREC magic header";
        return rep;
    }

    const size_t payload_len  = raw_bytes.size() - kVjRecFooterBytes;
    const uint32_t stored_crc = read_le32(&raw_bytes[payload_len]);
    const uint32_t calc_crc   = compute_tas_crc32(raw_bytes.subspan(0u, payload_len));
    if (stored_crc != calc_crc) {
        rep.message = "VJREC CRC32 checksum mismatch";
        return rep;
    }

    const uint16_t version = read_le16(&raw_bytes[4]);
    if (version != kVjRecFormatVersion) {
        rep.message = "Unsupported VJREC format version";
        return rep;
    }

    TasMovie parsed{};
    parsed.meta.video_hz_millihz = read_le32(&raw_bytes[8]);
    parsed.meta.seed             = read_le32(&raw_bytes[12]);
    const uint32_t declared_frames = read_le32(&raw_bytes[16]);
    const uint32_t run_count       = read_le32(&raw_bytes[20]);

    size_t gid_len = 0u;
    while (gid_len < 8u && raw_bytes[24u + gid_len] != 0u) {
        ++gid_len;
    }
    parsed.meta.game_id.assign(reinterpret_cast<const char*>(&raw_bytes[24]), gid_len);

    const uint16_t desc_len = read_le16(&raw_bytes[32]);
    if (kVjRecFixedHeaderBytes + desc_len > payload_len) {
        rep.message = "VJREC description length exceeds payload bounds";
        return rep;
    }
    parsed.meta.description.assign(
        reinterpret_cast<const char*>(&raw_bytes[kVjRecFixedHeaderBytes]),
        desc_len
    );

    const size_t runs_offset = kVjRecFixedHeaderBytes + desc_len;
    const size_t remaining   = payload_len - runs_offset;
    if (run_count > (remaining / kVjRecRunBytes) || (static_cast<size_t>(run_count) * kVjRecRunBytes) != remaining) {
        rep.message = "VJREC run table size mismatch";
        return rep;
    }

    parsed.runs.reserve(run_count);
    uint64_t frame_sum = 0u;
    for (uint32_t i = 0u; i < run_count; ++i) {
        const uint8_t* p = &raw_bytes[runs_offset + static_cast<size_t>(i) * kVjRecRunBytes];
        TasRleRun r{};
        r.repeat_count    = read_le32(p);
        r.input.buttons   = read_le16(p + 4u);
        r.input.l_trigger = p[6u];
        r.input.r_trigger = p[7u];
        r.input.stick_x   = static_cast<int8_t>(p[8u]);
        r.input.stick_y   = static_cast<int8_t>(p[9u]);
        r.input.c_x       = static_cast<int8_t>(p[10u]);
        r.input.c_y       = static_cast<int8_t>(p[11u]);

        if (r.repeat_count == 0u) {
            rep.message = "VJREC contains zero-length RLE run";
            return rep;
        }
        frame_sum += r.repeat_count;
        if (frame_sum > std::numeric_limits<uint32_t>::max()) {
            rep.message = "VJREC total frame count overflow";
            return rep;
        }
        parsed.runs.push_back(r);
    }

    if (frame_sum != declared_frames) {
        rep.message = "VJREC declared total_frames does not match sum of RLE runs";
        return rep;
    }

    parsed.total_frames = declared_frames;
    out_movie           = std::move(parsed);
    rep.ok              = true;
    rep.crc32           = calc_crc;
    rep.message         = "OK";
    return rep;
}

std::string export_vjrec_text(const TasMovie& movie) {
    std::ostringstream oss;
    oss << "# VJREC v" << kVjRecFormatVersion << "\n";
    oss << "game_id=" << movie.meta.game_id << "\n";
    oss << "hz_mhz=" << movie.meta.video_hz_millihz << "\n";
    oss << "seed=" << movie.meta.seed << "\n";
    oss << "desc=" << movie.meta.description << "\n";

    char line_buf[160];
    for (const auto& r : movie.runs) {
        std::snprintf(
            line_buf,
            sizeof(line_buf),
            "frames=%u btn=0x%04X L=%u R=%u S=%d,%d C=%d,%d\n",
            r.repeat_count,
            static_cast<unsigned>(r.input.buttons),
            static_cast<unsigned>(r.input.l_trigger),
            static_cast<unsigned>(r.input.r_trigger),
            static_cast<int>(r.input.stick_x),
            static_cast<int>(r.input.stick_y),
            static_cast<int>(r.input.c_x),
            static_cast<int>(r.input.c_y)
        );
        oss << line_buf;
    }
    return oss.str();
}

TasCodecReport import_vjrec_text(std::string_view text, TasMovie& out_movie) {
    TasCodecReport rep{};
    out_movie = TasMovie{};
    TasMovie parsed{};
    uint64_t frame_sum = 0u;

    size_t pos = 0u;
    while (pos < text.size()) {
        const size_t nl = text.find('\n', pos);
        const std::string_view raw_line = (nl == std::string_view::npos)
                                              ? text.substr(pos)
                                              : text.substr(pos, nl - pos);
        pos = (nl == std::string_view::npos) ? text.size() : (nl + 1u);

        const std::string line = trim_line(raw_line);
        if (line.empty() || line[0] == '#') {
            continue;
        }
        if (line.rfind("game_id=", 0u) == 0u) {
            parsed.meta.game_id = line.substr(8u);
            continue;
        }
        if (line.rfind("hz_mhz=", 0u) == 0u) {
            parsed.meta.video_hz_millihz = static_cast<uint32_t>(std::stoul(line.substr(7u)));
            continue;
        }
        if (line.rfind("seed=", 0u) == 0u) {
            parsed.meta.seed = static_cast<uint32_t>(std::stoul(line.substr(5u)));
            continue;
        }
        if (line.rfind("desc=", 0u) == 0u) {
            parsed.meta.description = line.substr(5u);
            continue;
        }

        unsigned long repeat = 0ul;
        unsigned long btn    = 0ul;
        unsigned long lt     = 0ul;
        unsigned long rt     = 0ul;
        long          sx     = 0l;
        long          sy     = 0l;
        long          cx     = 0l;
        long          cy     = 0l;
        bool parsed_ok = false;
        {
            auto parse_prefix = [](const char*& p, const char* prefix) -> bool {
                const size_t len = std::strlen(prefix);
                if (std::strncmp(p, prefix, len) != 0) return false;
                p += len;
                return true;
            };
            const char* p = line.c_str();
            char* ep = nullptr;
            if (parse_prefix(p, "frames=")) {
                repeat = std::strtoul(p, &ep, 10);
                if (ep != p) {
                    p = ep;
                    if (parse_prefix(p, " btn=")) {
                        btn = std::strtoul(p, &ep, 16);
                        if (ep != p) {
                            p = ep;
                            if (parse_prefix(p, " L=")) {
                                lt = std::strtoul(p, &ep, 10);
                                if (ep != p) {
                                    p = ep;
                                    if (parse_prefix(p, " R=")) {
                                        rt = std::strtoul(p, &ep, 10);
                                        if (ep != p) {
                                            p = ep;
                                            if (parse_prefix(p, " S=")) {
                                                sx = std::strtol(p, &ep, 10);
                                                if (ep != p && *ep == ',') {
                                                    p = ep + 1;
                                                    sy = std::strtol(p, &ep, 10);
                                                    if (ep != p) {
                                                        p = ep;
                                                        if (parse_prefix(p, " C=")) {
                                                            cx = std::strtol(p, &ep, 10);
                                                            if (ep != p && *ep == ',') {
                                                                p = ep + 1;
                                                                cy = std::strtol(p, &ep, 10);
                                                                parsed_ok = (ep != p && *ep == '\0');
                                                            }
                                                        }
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
        if (!parsed_ok || repeat == 0ul || btn > 0xFFFFul || lt > 255ul || rt > 255ul ||
            sx < -128l || sx > 127l || sy < -128l || sy > 127l ||
            cx < -128l || cx > 127l || cy < -128l || cy > 127l) {
            rep.message = "Malformed VJREC text line: " + line;
            return rep;
        }

        TasRleRun run{};
        run.repeat_count    = static_cast<uint32_t>(repeat);
        run.input.buttons   = static_cast<uint16_t>(btn);
        run.input.l_trigger = static_cast<uint8_t>(lt);
        run.input.r_trigger = static_cast<uint8_t>(rt);
        run.input.stick_x   = static_cast<int8_t>(sx);
        run.input.stick_y   = static_cast<int8_t>(sy);
        run.input.c_x       = static_cast<int8_t>(cx);
        run.input.c_y       = static_cast<int8_t>(cy);
        frame_sum += repeat;
        if (frame_sum > std::numeric_limits<uint32_t>::max()) {
            rep.message = "VJREC text total frame overflow";
            return rep;
        }
        parsed.runs.push_back(run);
    }

    parsed.total_frames = static_cast<uint32_t>(frame_sum);
    out_movie           = std::move(parsed);
    rep.ok              = true;
    rep.message         = "OK";
    return rep;
}

// ============================================================================
// VjTasRecorder
// ============================================================================

void VjTasRecorder::begin(const TasMovieMetadata& meta) {
    movie_      = TasMovie{};
    movie_.meta = meta;
}

void VjTasRecorder::record_frame(const TasPadFrame& input) {
    record_frames(input, 1u);
}

void VjTasRecorder::record_frames(const TasPadFrame& input, uint32_t count) {
    if (count == 0u) {
        return;
    }
    if (!movie_.runs.empty() && movie_.runs.back().input == input) {
        movie_.runs.back().repeat_count += count;
    } else {
        movie_.runs.push_back(TasRleRun{ count, input });
    }
    movie_.total_frames += count;
}

// ============================================================================
// VjTasPlayer
// ============================================================================

bool VjTasPlayer::load_movie(const TasMovie& movie) {
    run_end_frames_.clear();
    run_end_frames_.reserve(movie.runs.size());
    uint64_t sum = 0u;
    for (const auto& r : movie.runs) {
        if (r.repeat_count == 0u) {
            return false;
        }
        sum += r.repeat_count;
        if (sum > std::numeric_limits<uint32_t>::max()) {
            return false;
        }
        run_end_frames_.push_back(static_cast<uint32_t>(sum));
    }
    if (sum != movie.total_frames) {
        return false;
    }
    movie_ = movie;
    reset();
    return true;
}

void VjTasPlayer::reset() noexcept {
    current_frame_ = 0u;
    current_run_   = 0u;
    offset_in_run_ = 0u;
}

bool VjTasPlayer::locate_frame(uint32_t frame_index, size_t& out_run_idx, uint32_t& out_offset_in_run) const noexcept {
    if (frame_index >= movie_.total_frames || run_end_frames_.empty()) {
        return false;
    }
    // First run whose exclusive end > frame_index
    const auto it = std::upper_bound(run_end_frames_.begin(), run_end_frames_.end(), frame_index);
    if (it == run_end_frames_.end()) {
        return false;
    }
    const size_t idx      = static_cast<size_t>(it - run_end_frames_.begin());
    const uint32_t start  = (idx == 0u) ? 0u : run_end_frames_[idx - 1u];
    out_run_idx           = idx;
    out_offset_in_run     = frame_index - start;
    return true;
}

bool VjTasPlayer::seek(uint32_t frame_index) noexcept {
    if (frame_index == movie_.total_frames) {
        current_frame_ = movie_.total_frames;
        current_run_   = movie_.runs.size();
        offset_in_run_ = 0u;
        return true;
    }
    size_t run_idx = 0u;
    uint32_t off   = 0u;
    if (!locate_frame(frame_index, run_idx, off)) {
        return false;
    }
    current_frame_ = frame_index;
    current_run_   = run_idx;
    offset_in_run_ = off;
    return true;
}

bool VjTasPlayer::next_frame(TasPadFrame& out_input, uint32_t& out_frame_index) noexcept {
    if (current_frame_ >= movie_.total_frames || current_run_ >= movie_.runs.size()) {
        return false;
    }
    out_input       = movie_.runs[current_run_].input;
    out_frame_index = current_frame_;
    ++current_frame_;
    ++offset_in_run_;
    if (offset_in_run_ >= movie_.runs[current_run_].repeat_count) {
        ++current_run_;
        offset_in_run_ = 0u;
    }
    return true;
}

bool VjTasPlayer::peek_frame(uint32_t frame_index, TasPadFrame& out_input) const noexcept {
    size_t run_idx = 0u;
    uint32_t off   = 0u;
    if (!locate_frame(frame_index, run_idx, off)) {
        return false;
    }
    out_input = movie_.runs[run_idx].input;
    return true;
}

} // namespace vj::runtime
