#include "vj_v13_cleanroom_savestate_base.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <utility>

namespace ngc {

namespace {

inline constexpr std::array<uint8_t, 4> kMagic = {'N', 'G', 'C', 'S'};
inline constexpr uint64_t kFnvOffsetBasis64 = 14695981039346656037ull;
inline constexpr uint64_t kFnvPrime64 = 1099511628211ull;
constexpr std::size_t kHeaderBytes = 20u;
constexpr std::size_t kMaxGameIdBytes = 16u;
constexpr std::size_t kPayloadOverheadBytes = 4u + kMaxGameIdBytes + 8u + 4u + 4u + 32u * 4u + 4u;

void append_u32_le(std::vector<uint8_t>& buf, uint32_t v) {
    buf.push_back(static_cast<uint8_t>(v & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 16u) & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 24u) & 0xFFu));
}

void append_u64_le(std::vector<uint8_t>& buf, uint64_t v) {
    for (uint32_t i = 0u; i < 8u; ++i) {
        buf.push_back(static_cast<uint8_t>((v >> (i * 8u)) & 0xFFull));
    }
}

bool read_u32_le(const std::vector<uint8_t>& buf, std::size_t& off, uint32_t& out) noexcept {
    if (off + 4u > buf.size()) {
        return false;
    }
    out = static_cast<uint32_t>(buf[off]) |
          (static_cast<uint32_t>(buf[off + 1u]) << 8u) |
          (static_cast<uint32_t>(buf[off + 2u]) << 16u) |
          (static_cast<uint32_t>(buf[off + 3u]) << 24u);
    off += 4u;
    return true;
}

bool read_u64_le(const std::vector<uint8_t>& buf, std::size_t& off, uint64_t& out) noexcept {
    if (off + 8u > buf.size()) {
        return false;
    }
    uint64_t v = 0ull;
    for (uint32_t i = 0u; i < 8u; ++i) {
        v |= (static_cast<uint64_t>(buf[off + i]) << (i * 8u));
    }
    off += 8u;
    out = v;
    return true;
}

}  // namespace

NgcCleanroomSavestateBase::NgcCleanroomSavestateBase(
    NgcGameProfile profile,
    std::string slot_directory,
    uint32_t ring_slot_count)
    : profile_(std::move(profile)),
      slot_directory_(std::move(slot_directory)),
      ring_slot_count_(std::clamp(ring_slot_count, 1u, kNgcCleanroomMaxSlotCount)) {}

uint64_t NgcCleanroomSavestateBase::compute_fnv1a_64(const uint8_t* data, std::size_t len) noexcept {
    uint64_t hash = kFnvOffsetBasis64;
    if (data == nullptr) {
        return hash;
    }
    for (std::size_t i = 0u; i < len; ++i) {
        hash ^= static_cast<uint64_t>(data[i]);
        hash *= kFnvPrime64;
    }
    return hash;
}

bool NgcCleanroomSavestateBase::is_valid_game_id(const std::string& gid) noexcept {
    if (gid.size() < 4u || gid.size() > kMaxGameIdBytes) {
        return false;
    }
    for (const char ch : gid) {
        const bool alphanumeric = (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
                                  (ch >= '0' && ch <= '9');
        if (!alphanumeric && ch != '_' && ch != '-') {
            return false;
        }
    }
    return true;
}

uint32_t NgcCleanroomSavestateBase::advance_ring_slot() noexcept {
    const uint32_t current = active_ring_slot_;
    active_ring_slot_ = (active_ring_slot_ + 1u) % ring_slot_count_;
    return current;
}

std::string NgcCleanroomSavestateBase::slot_file_path(uint32_t slot) const {
    char fname[64] = {};
    std::snprintf(fname, sizeof(fname), "slot_%02u.ngcs", static_cast<unsigned>(slot));
    if (slot_directory_.empty()) {
        return std::string(fname);
    }
    const char back = slot_directory_.back();
    if (back == '/' || back == '\\') {
        return slot_directory_ + fname;
    }
    return slot_directory_ + "/" + fname;
}

NgcSavestateError NgcCleanroomSavestateBase::serialize_snapshot(
    const NgcSavestateSnapshot& snapshot,
    std::vector<uint8_t>& out_bytes) const {
    if (!is_valid_game_id(profile_.game_id)) {
        return NgcSavestateError::InvalidProfile;
    }
    if (snapshot.game_id != profile_.game_id) {
        return NgcSavestateError::GameIdMismatch;
    }
    if (snapshot.mem1_raw.size() > std::numeric_limits<uint32_t>::max() - kPayloadOverheadBytes ||
        (profile_.mem1_size > 0u && snapshot.mem1_raw.size() > profile_.mem1_size)) {
        return NgcSavestateError::PayloadSizeMismatch;
    }

    std::vector<uint8_t> payload;
    payload.reserve(64u + 32u * 4u + snapshot.mem1_raw.size());

    append_u32_le(payload, static_cast<uint32_t>(snapshot.game_id.size()));
    for (const char ch : snapshot.game_id) {
        payload.push_back(static_cast<uint8_t>(ch));
    }
    append_u64_le(payload, snapshot.frame_counter);
    append_u32_le(payload, snapshot.pc);
    append_u32_le(payload, snapshot.state_flags);
    for (const uint32_t reg : snapshot.gpr) {
        append_u32_le(payload, reg);
    }
    append_u32_le(payload, static_cast<uint32_t>(snapshot.mem1_raw.size()));
    payload.insert(payload.end(), snapshot.mem1_raw.begin(), snapshot.mem1_raw.end());

    const uint64_t digest = compute_fnv1a_64(payload.data(), payload.size());

    out_bytes.clear();
    out_bytes.reserve(kHeaderBytes + payload.size());
    out_bytes.insert(out_bytes.end(), kMagic.begin(), kMagic.end());
    append_u32_le(out_bytes, kNgcCleanroomSavestateVersion);
    append_u32_le(out_bytes, static_cast<uint32_t>(payload.size()));
    append_u64_le(out_bytes, digest);
    out_bytes.insert(out_bytes.end(), payload.begin(), payload.end());
    return NgcSavestateError::Ok;
}

NgcSavestateLoadResult NgcCleanroomSavestateBase::deserialize_snapshot(
    const std::vector<uint8_t>& bytes,
    std::vector<uint8_t>* target_live_mem1,
    bool apply_restore) const {
    NgcSavestateLoadResult res{};
    res.shadow_dry_run = !apply_restore;
    res.live_mem1_mutated = false;

    if (!is_valid_game_id(profile_.game_id)) {
        res.error = NgcSavestateError::InvalidProfile;
        return res;
    }
    if (bytes.size() < kHeaderBytes ||
        bytes[0] != kMagic[0] || bytes[1] != kMagic[1] ||
        bytes[2] != kMagic[2] || bytes[3] != kMagic[3]) {
        res.error = NgcSavestateError::BadMagic;
        return res;
    }

    std::size_t off = 4u;
    uint32_t version = 0u;
    uint32_t payload_size = 0u;
    uint64_t stored_digest = 0ull;
    if (!read_u32_le(bytes, off, version) ||
        !read_u32_le(bytes, off, payload_size) ||
        !read_u64_le(bytes, off, stored_digest)) {
        res.error = NgcSavestateError::PayloadSizeMismatch;
        return res;
    }
    if (version != kNgcCleanroomSavestateVersion) {
        res.error = NgcSavestateError::UnsupportedVersion;
        return res;
    }
    if (payload_size != bytes.size() - off) {
        res.error = NgcSavestateError::PayloadSizeMismatch;
        return res;
    }

    const uint64_t actual_digest = compute_fnv1a_64(bytes.data() + off, static_cast<std::size_t>(payload_size));
    if (actual_digest != stored_digest) {
        res.error = NgcSavestateError::ChecksumMismatch;
        return res;
    }

    uint32_t gid_len = 0u;
    if (!read_u32_le(bytes, off, gid_len) || gid_len < 4u ||
        gid_len > kMaxGameIdBytes || gid_len > bytes.size() - off) {
        res.error = NgcSavestateError::PayloadSizeMismatch;
        return res;
    }
    std::string gid(reinterpret_cast<const char*>(bytes.data() + off), static_cast<std::size_t>(gid_len));
    off += static_cast<std::size_t>(gid_len);

    if (gid != profile_.game_id) {
        res.error = NgcSavestateError::GameIdMismatch;
        return res;
    }

    NgcSavestateSnapshot snap{};
    snap.game_id = std::move(gid);
    if (!read_u64_le(bytes, off, snap.frame_counter) ||
        !read_u32_le(bytes, off, snap.pc) ||
        !read_u32_le(bytes, off, snap.state_flags)) {
        res.error = NgcSavestateError::PayloadSizeMismatch;
        return res;
    }
    for (uint32_t& reg : snap.gpr) {
        if (!read_u32_le(bytes, off, reg)) {
            res.error = NgcSavestateError::PayloadSizeMismatch;
            return res;
        }
    }

    uint32_t mem1_len = 0u;
    if (!read_u32_le(bytes, off, mem1_len) || mem1_len != bytes.size() - off) {
        res.error = NgcSavestateError::PayloadSizeMismatch;
        return res;
    }
    if (profile_.mem1_size > 0u && mem1_len > profile_.mem1_size) {
        res.error = NgcSavestateError::PayloadSizeMismatch;
        return res;
    }

    snap.mem1_raw.assign(bytes.begin() + static_cast<std::ptrdiff_t>(off), bytes.end());
    res.verified_fnv1a64 = actual_digest;

    if (apply_restore && target_live_mem1 == nullptr) {
        res.error = NgcSavestateError::MissingRestoreTarget;
        return res;
    }
    if (apply_restore) {
        *target_live_mem1 = snap.mem1_raw;
        res.live_mem1_mutated = true;
    }

    res.snapshot = std::move(snap);
    res.error = NgcSavestateError::Ok;
    return res;
}

NgcSavestateError NgcCleanroomSavestateBase::save_slot(uint32_t slot, const NgcSavestateSnapshot& snapshot) const {
    if (slot >= ring_slot_count_) {
        return NgcSavestateError::InvalidSlot;
    }
    std::vector<uint8_t> encoded;
    const NgcSavestateError err = serialize_snapshot(snapshot, encoded);
    if (err != NgcSavestateError::Ok) {
        return err;
    }
    // Claim an adjacent staging directory so separate instances never share a temp file.
    static std::atomic<uint64_t> sequence{0u};
    const std::filesystem::path destination(slot_file_path(slot));
    const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
    std::filesystem::path staging = destination;
    staging += ".tmp-" + std::to_string(tick) + "-" +
               std::to_string(sequence.fetch_add(1u, std::memory_order_relaxed));
    std::error_code ec;
    if (!std::filesystem::create_directory(staging, ec)) {
        return NgcSavestateError::IoError;
    }
    const auto pending = staging / "snapshot";
    std::ofstream out(pending, std::ios::binary);
    out.write(reinterpret_cast<const char*>(encoded.data()), static_cast<std::streamsize>(encoded.size()));
    out.close();
    if (out) {
        std::filesystem::rename(pending, destination, ec);
    }
    const bool saved = out.good() && !ec;
    std::filesystem::remove(pending, ec);
    std::filesystem::remove(staging, ec);
    return saved ? NgcSavestateError::Ok : NgcSavestateError::IoError;
}

NgcSavestateError NgcCleanroomSavestateBase::save_next_ring_slot(
    const NgcSavestateSnapshot& snapshot,
    uint32_t* used_slot) {
    const uint32_t slot = active_ring_slot_;
    const auto result = save_slot(slot, snapshot);
    if (result == NgcSavestateError::Ok) {
        (void)advance_ring_slot();
        if (used_slot != nullptr) {
            *used_slot = slot;
        }
    }
    return result;
}

NgcSavestateLoadResult NgcCleanroomSavestateBase::load_slot(
    uint32_t slot,
    std::vector<uint8_t>* target_live_mem1,
    bool apply_restore) const {
    NgcSavestateLoadResult res{};
    res.shadow_dry_run = !apply_restore;
    if (slot >= ring_slot_count_) {
        res.error = NgcSavestateError::InvalidSlot;
        return res;
    }
    std::ifstream in(slot_file_path(slot), std::ios::binary | std::ios::ate);
    if (!in.is_open()) {
        res.error = NgcSavestateError::IoError;
        return res;
    }
    const std::streampos end_pos = in.tellg();
    if (end_pos < 0) {
        res.error = NgcSavestateError::IoError;
        return res;
    }
    const auto file_size = static_cast<uintmax_t>(static_cast<std::streamoff>(end_pos));
    const uintmax_t max_payload = profile_.mem1_size > 0u
        ? static_cast<uintmax_t>(profile_.mem1_size) + kPayloadOverheadBytes
        : std::numeric_limits<uint32_t>::max();
    if (file_size > kHeaderBytes + max_payload ||
        file_size > static_cast<uintmax_t>(std::vector<uint8_t>{}.max_size()) ||
        file_size > static_cast<uintmax_t>(std::numeric_limits<std::streamsize>::max())) {
        res.error = NgcSavestateError::PayloadSizeMismatch;
        return res;
    }
    std::vector<uint8_t> raw(static_cast<std::size_t>(file_size));
    in.seekg(0, std::ios::beg);
    if (!raw.empty()) {
        in.read(reinterpret_cast<char*>(raw.data()), static_cast<std::streamsize>(raw.size()));
    }
    if (!in) {
        res.error = NgcSavestateError::IoError;
        return res;
    }
    return deserialize_snapshot(raw, target_live_mem1, apply_restore);
}

}  // namespace ngc
