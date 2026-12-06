#include "runtime/vj_iso_gcm_disc_verifier.hpp"

#include <algorithm>
#include <bit>
#include <cstring>

namespace vj::runtime {

namespace {

[[nodiscard]] uint32_t read_be32(const uint8_t* p) noexcept {
    return (static_cast<uint32_t>(p[0]) << 24u) |
           (static_cast<uint32_t>(p[1]) << 16u) |
           (static_cast<uint32_t>(p[2]) << 8u) |
           static_cast<uint32_t>(p[3]);
}

[[nodiscard]] uint32_t read_le32(const uint8_t* p) noexcept {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8u) |
           (static_cast<uint32_t>(p[2]) << 16u) |
           (static_cast<uint32_t>(p[3]) << 24u);
}

constexpr std::array<uint32_t, 64u> kSha256K = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, ((uint32_t{0x80u} << 24u) | 0x00deb1feu), 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
};

void sha256_compress(uint32_t state[8], const uint8_t block[64]) noexcept {
    uint32_t w[64]{};
    for (size_t i = 0u; i < 16u; ++i) {
        w[i] = read_be32(block + i * 4u);
    }
    for (size_t i = 16u; i < 64u; ++i) {
        const uint32_t s0 = std::rotr(w[i - 15u], 7) ^ std::rotr(w[i - 15u], 18) ^ (w[i - 15u] >> 3u);
        const uint32_t s1 = std::rotr(w[i - 2u], 17) ^ std::rotr(w[i - 2u], 19) ^ (w[i - 2u] >> 10u);
        w[i] = w[i - 16u] + s0 + w[i - 7u] + s1;
    }
    uint32_t a = state[0], b = state[1], c = state[2], d = state[3];
    uint32_t e = state[4], f = state[5], g = state[6], h = state[7];
    for (size_t i = 0u; i < 64u; ++i) {
        const uint32_t s1 = std::rotr(e, 6) ^ std::rotr(e, 11) ^ std::rotr(e, 25);
        const uint32_t ch = (e & f) ^ ((~e) & g);
        const uint32_t temp1 = h + s1 + ch + kSha256K[i] + w[i];
        const uint32_t s0 = std::rotr(a, 2) ^ std::rotr(a, 13) ^ std::rotr(a, 22);
        const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        const uint32_t temp2 = s0 + maj;
        h = g; g = f; f = e; e = d + temp1;
        d = c; c = b; b = a; a = temp1 + temp2;
    }
    state[0] += a; state[1] += b; state[2] += c; state[3] += d;
    state[4] += e; state[5] += f; state[6] += g; state[7] += h;
}

} // namespace

IsoVerRegion VjIsoGcmDiscVerifier::classify_region(const std::string& game_id) noexcept {
    if (game_id.size() < 4u) {
        return IsoVerRegion::Unknown;
    }
    switch (game_id[3]) {
        case 'J': return IsoVerRegion::NtscJ;
        case 'E': return IsoVerRegion::NtscU;
        case 'P': return IsoVerRegion::PalE;
        default:  return IsoVerRegion::Unknown;
    }
}

bool VjIsoGcmDiscVerifier::is_supported_vj_game_id(const std::string& game_id) noexcept {
    return game_id == "GVFJ08" || game_id == "GVFE08" || game_id == "GVFP08";
}

uint64_t VjIsoGcmDiscVerifier::compute_fnv1a64(std::span<const uint8_t> data) noexcept {
    uint64_t h = 14695981039346656037ull;
    for (uint8_t b : data) {
        h ^= static_cast<uint64_t>(b);
        h *= 1099511628211ull;
    }
    return h;
}

std::array<uint8_t, 32u> VjIsoGcmDiscVerifier::compute_sha256(std::span<const uint8_t> data) noexcept {
    uint32_t state[8] = {
        0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
        0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u
    };
    size_t pos = 0u;
    while (pos + 64u <= data.size()) {
        sha256_compress(state, data.data() + pos);
        pos += 64u;
    }
    uint8_t tail[128]{};
    const size_t rem = data.size() - pos;
    if (rem > 0u) {
        std::memcpy(tail, data.data() + pos, rem);
    }
    tail[rem] = 0x80u;
    const size_t padded_len = (rem + 9u <= 64u) ? 64u : 128u;
    const uint64_t bit_len = static_cast<uint64_t>(data.size()) * 8ull;
    for (int i = 0; i < 8; ++i) {
        tail[padded_len - 8u + static_cast<size_t>(i)] =
            static_cast<uint8_t>((bit_len >> ((7 - i) * 8)) & 0xFFull);
    }
    sha256_compress(state, tail);
    if (padded_len == 128u) {
        sha256_compress(state, tail + 64u);
    }
    std::array<uint8_t, 32u> digest{};
    for (size_t i = 0u; i < 8u; ++i) {
        digest[i * 4u + 0u] = static_cast<uint8_t>((state[i] >> 24u) & 0xFFu);
        digest[i * 4u + 1u] = static_cast<uint8_t>((state[i] >> 16u) & 0xFFu);
        digest[i * 4u + 2u] = static_cast<uint8_t>((state[i] >> 8u) & 0xFFu);
        digest[i * 4u + 3u] = static_cast<uint8_t>(state[i] & 0xFFu);
    }
    return digest;
}

std::string VjIsoGcmDiscVerifier::compute_sha256_hex(std::span<const uint8_t> data) {
    static constexpr char kHex[] = "0123456789abcdef";
    const auto d = compute_sha256(data);
    std::string out;
    out.reserve(64u);
    for (uint8_t b : d) {
        out.push_back(kHex[(b >> 4u) & 0xFu]);
        out.push_back(kHex[b & 0xFu]);
    }
    return out;
}

std::string VjIsoGcmDiscVerifier::extract_cstr(const uint8_t* p, size_t max_len) {
    size_t n = 0u;
    while (n < max_len && p[n] != 0u) {
        ++n;
    }
    return std::string(reinterpret_cast<const char*>(p), n);
}

IsoVerCisoMapping VjIsoGcmDiscVerifier::translate_ciso_offset(
    std::span<const uint8_t> ciso_header_32k,
    uint64_t logical_offset
) noexcept {
    IsoVerCisoMapping out{};
    if (ciso_header_32k.size() < kIsoVerCisoHeaderBytes ||
        std::memcmp(ciso_header_32k.data(), "CISO", 4u) != 0) {
        return out;
    }
    const uint32_t block_size = read_le32(ciso_header_32k.data() + 4u);
    if (block_size == 0u || (block_size & (block_size - 1u)) != 0u) {
        return out;
    }
    const uint64_t blk_idx64 = logical_offset / block_size;
    if (blk_idx64 >= kIsoVerCisoMapEntries) {
        return out;
    }
    const uint32_t blk_idx = static_cast<uint32_t>(blk_idx64);
    const uint32_t off_in_blk = static_cast<uint32_t>(logical_offset % block_size);
    const uint8_t* map = ciso_header_32k.data() + 8u;

    out.ok = true;
    out.block_index = blk_idx;
    out.offset_in_block = off_in_blk;
    if (map[blk_idx] == 0u) {
        out.is_sparse_zero = true;
        out.physical_offset = 0ull;
        return out;
    }

    uint32_t phys_blk = 0u;
    for (uint32_t i = 0u; i < blk_idx; ++i) {
        if (map[i] != 0u) {
            ++phys_blk;
        }
    }
    out.is_sparse_zero = false;
    out.physical_offset = static_cast<uint64_t>(kIsoVerCisoHeaderBytes) +
                          static_cast<uint64_t>(phys_blk) * block_size + off_in_blk;
    return out;
}

IsoVerDiscReport VjIsoGcmDiscVerifier::verify_raw_iso(
    std::span<const uint8_t> image_bytes,
    uint64_t logical_disc_size
) {
    IsoVerDiscReport rep{};
    if (image_bytes.size() < kIsoVerBootBinBytes) {
        rep.status = IsoVerStatus::BufferTooSmall;
        return rep;
    }

    const uint64_t disc_limit = (logical_disc_size > 0ull) ? logical_disc_size : image_bytes.size();
    const uint32_t gc_magic = read_be32(image_bytes.data() + 0x001Cu);
    if (gc_magic != kIsoVerGcMagic) {
        rep.status = IsoVerStatus::InvalidGcMagic;
        return rep;
    }

    rep.game_id = extract_cstr(image_bytes.data(), 6u);
    rep.region = classify_region(rep.game_id);
    rep.is_known_vj_disc = is_supported_vj_game_id(rep.game_id);
    rep.disc_number = image_bytes[6];
    rep.revision = image_bytes[7];
    rep.title = extract_cstr(image_bytes.data() + 0x0020u, 0x03E0u);

    rep.dol_offset = read_be32(image_bytes.data() + 0x0420u);
    rep.fst_offset = read_be32(image_bytes.data() + 0x0424u);
    rep.fst_size = read_be32(image_bytes.data() + 0x0428u);
    rep.fst_max_size = read_be32(image_bytes.data() + 0x042Cu);

    if (rep.dol_offset < kIsoVerApploaderOffset || static_cast<uint64_t>(rep.dol_offset) >= disc_limit) {
        rep.status = IsoVerStatus::OutOfBoundsDolOffset;
        return rep;
    }
    if (rep.fst_offset < kIsoVerApploaderOffset ||
        static_cast<uint64_t>(rep.fst_offset) + rep.fst_size > disc_limit) {
        rep.status = IsoVerStatus::OutOfBoundsFstRange;
        return rep;
    }

    if (image_bytes.size() >= kIsoVerApploaderOffset + 32u) {
        const uint8_t* app = image_bytes.data() + kIsoVerApploaderOffset;
        rep.apploader.present = true;
        rep.apploader.build_date = extract_cstr(app, 16u);
        rep.apploader.entry_point = read_be32(app + 16u);
        rep.apploader.code_size = read_be32(app + 20u);
        rep.apploader.trailer_size = read_be32(app + 24u);
        if (static_cast<uint64_t>(kIsoVerApploaderOffset) + 32ull +
                rep.apploader.code_size + rep.apploader.trailer_size > disc_limit) {
            rep.status = IsoVerStatus::InvalidApploaderRange;
            return rep;
        }
    }

    const auto hdr_span = image_bytes.subspan(0u, kIsoVerBootBinBytes);
    rep.header_fnv1a64 = compute_fnv1a64(hdr_span);
    rep.header_sha256_hex = compute_sha256_hex(hdr_span);
    rep.status = IsoVerStatus::Ok;
    return rep;
}

IsoVerDiscReport VjIsoGcmDiscVerifier::verify_ciso_container(std::span<const uint8_t> ciso_bytes) {
    IsoVerDiscReport rep{};
    rep.is_ciso = true;
    if (ciso_bytes.size() < kIsoVerCisoHeaderBytes ||
        std::memcmp(ciso_bytes.data(), "CISO", 4u) != 0) {
        rep.status = IsoVerStatus::InvalidCisoHeader;
        return rep;
    }
    const uint32_t block_size = read_le32(ciso_bytes.data() + 4u);
    if (block_size < 0x4000u || (block_size & (block_size - 1u)) != 0u) {
        rep.status = IsoVerStatus::InvalidCisoHeader;
        return rep;
    }

    const uint8_t* map = ciso_bytes.data() + 8u;
    uint32_t present = 0u;
    uint32_t highest_present_idx = 0u;
    for (uint32_t i = 0u; i < kIsoVerCisoMapEntries; ++i) {
        if (map[i] != 0u) {
            ++present;
            highest_present_idx = i;
        }
    }
    if (present == 0u || map[0] == 0u) {
        rep.status = IsoVerStatus::InvalidCisoHeader;
        return rep;
    }

    const auto map0 = translate_ciso_offset(ciso_bytes.subspan(0u, kIsoVerCisoHeaderBytes), 0ull);
    if (!map0.ok || map0.is_sparse_zero || map0.physical_offset + kIsoVerApploaderOffset + 32u > ciso_bytes.size()) {
        rep.status = IsoVerStatus::BufferTooSmall;
        return rep;
    }

    const uint64_t logical_size = static_cast<uint64_t>(highest_present_idx + 1u) * block_size;
    const size_t avail_block0 = static_cast<size_t>(std::min<uint64_t>(
        block_size,
        ciso_bytes.size() - map0.physical_offset
    ));
    rep = verify_raw_iso(ciso_bytes.subspan(static_cast<size_t>(map0.physical_offset), avail_block0), logical_size);
    rep.is_ciso = true;
    rep.ciso_block_size = block_size;
    rep.ciso_present_blocks = present;
    return rep;
}

} // namespace vj::runtime
