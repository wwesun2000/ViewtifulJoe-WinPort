#include "vj_hd_texture_pack.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>

namespace vj::gfx {

namespace {

std::string to_lower_ascii(std::string_view sv) {
    std::string s;
    s.reserve(sv.size());
    for (char c : sv) {
        s.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    return s;
}

bool parse_u32_dec(std::string_view sv, uint32_t& out) noexcept {
    if (sv.empty()) {
        return false;
    }
    uint64_t val = 0u;
    for (char c : sv) {
        if (c < '0' || c > '9') {
            return false;
        }
        val = val * 10u + static_cast<uint64_t>(c - '0');
        if (val > 0xFFFFFFFFull) {
            return false;
        }
    }
    out = static_cast<uint32_t>(val);
    return true;
}

bool parse_u64_hex(std::string_view sv, uint64_t& out) noexcept {
    if (sv.empty() || sv.size() > 16u) {
        return false;
    }
    uint64_t val = 0u;
    for (char c : sv) {
        uint64_t digit = 0u;
        if (c >= '0' && c <= '9') {
            digit = static_cast<uint64_t>(c - '0');
        } else if (c >= 'a' && c <= 'f') {
            digit = static_cast<uint64_t>(10 + (c - 'a'));
        } else if (c >= 'A' && c <= 'F') {
            digit = static_cast<uint64_t>(10 + (c - 'A'));
        } else {
            return false;
        }
        val = (val << 4u) | digit;
    }
    out = val;
    return true;
}

std::vector<std::string_view> split_char(std::string_view sv, char delim) {
    std::vector<std::string_view> parts;
    size_t start = 0u;
    while (start <= sv.size()) {
        const size_t pos = sv.find(delim, start);
        if (pos == std::string_view::npos) {
            parts.push_back(sv.substr(start));
            break;
        }
        parts.push_back(sv.substr(start, pos - start));
        start = pos + 1u;
    }
    return parts;
}

inline uint64_t mix64(uint64_t x) noexcept {
    x ^= (x >> 33u);
    x *= 0xFF51AFD7ED558CCDull;
    x ^= (x >> 33u);
    x *= 0xC4CEB9FE1A85EC53ull;
    x ^= (x >> 33u);
    return x;
}

} // namespace

uint64_t GcTextureFingerprint::lookup_key() const noexcept {
    return VjHdTexturePack::make_lookup_key(width, height, gx_format, tex_hash, tlut_hash, has_tlut);
}

uint64_t VjHdTexturePack::hash_bytes_64(std::span<const uint8_t> bytes) noexcept {
    uint64_t h = 14695981039346656037ull ^ static_cast<uint64_t>(bytes.size());
    for (uint8_t b : bytes) {
        h ^= static_cast<uint64_t>(b);
        h *= 1099511628211ull;
    }
    return mix64(h);
}

uint64_t VjHdTexturePack::make_lookup_key(
    uint32_t width,
    uint32_t height,
    uint8_t gx_format,
    uint64_t tex_hash,
    uint64_t tlut_hash,
    bool has_tlut
) noexcept {
    uint64_t k = mix64(tex_hash ^ (static_cast<uint64_t>(width) << 32u) ^ static_cast<uint64_t>(height));
    k ^= mix64((static_cast<uint64_t>(gx_format) << 56u) ^ (has_tlut ? (tlut_hash | 1ull) : 0ull));
    return mix64(k);
}

GcTextureFingerprint VjHdTexturePack::fingerprint_gc_texture(
    uint32_t width,
    uint32_t height,
    uint8_t gx_format,
    std::span<const uint8_t> tex_bytes,
    std::span<const uint8_t> tlut_bytes
) noexcept {
    GcTextureFingerprint fp{};
    fp.width     = width;
    fp.height    = height;
    fp.gx_format = gx_format;
    fp.tex_hash  = hash_bytes_64(tex_bytes);
    fp.has_tlut  = !tlut_bytes.empty();
    fp.tlut_hash = fp.has_tlut ? hash_bytes_64(tlut_bytes) : 0u;
    return fp;
}

DolphinTexNameInfo VjHdTexturePack::parse_dolphin_filename(std::string_view filename) {
    DolphinTexNameInfo info{};
    const size_t dot = filename.rfind('.');
    if (dot == std::string_view::npos || dot == 0u || dot + 1u >= filename.size()) {
        return info;
    }
    const std::string ext = to_lower_ascii(filename.substr(dot + 1u));
    if (ext != "png" && ext != "dds") {
        return info;
    }

    const std::string_view stem = filename.substr(0u, dot);
    auto parts = split_char(stem, '_');
    if (parts.size() < 4u || parts[0] != "tex1") {
        return info;
    }

    // Optional trailing _mip<N>
    if (parts.size() >= 5u && parts.back().size() > 3u && parts.back().substr(0u, 3u) == "mip") {
        uint32_t mip = 0u;
        if (!parse_u32_dec(parts.back().substr(3u), mip) || mip > 16u) {
            return info;
        }
        info.mip_level = static_cast<uint8_t>(mip);
        parts.pop_back();
    }

    if (parts.size() != 4u && parts.size() != 5u) {
        return info;
    }

    // Dimensions <W>x<H>
    const size_t x_pos = parts[1].find('x');
    if (x_pos == std::string_view::npos) {
        return info;
    }
    if (!parse_u32_dec(parts[1].substr(0u, x_pos), info.width) ||
        !parse_u32_dec(parts[1].substr(x_pos + 1u), info.height) ||
        info.width == 0u || info.height == 0u) {
        return info;
    }

    // Format integer
    uint32_t fmt = 0u;
    if (!parse_u32_dec(parts.back(), fmt) || fmt > 255u) {
        return info;
    }
    info.gx_format = static_cast<uint8_t>(fmt);

    if (parts.size() == 4u) {
        // tex1_<W>x<H>_<hash>_<fmt>
        if (!parse_u64_hex(parts[2], info.tex_hash)) {
            return info;
        }
        info.has_tlut  = false;
        info.tlut_hash = 0u;
    } else {
        // tex1_<W>x<H>_<hash>_<tlut>_<fmt>
        if (!parse_u64_hex(parts[2], info.tex_hash) ||
            !parse_u64_hex(parts[3], info.tlut_hash)) {
            return info;
        }
        info.has_tlut = true;
    }

    info.extension = ext;
    info.valid     = true;
    return info;
}

std::string VjHdTexturePack::format_dolphin_filename(const DolphinTexNameInfo& info) {
    char buf[160];
    if (info.has_tlut) {
        std::snprintf(
            buf,
            sizeof(buf),
            "tex1_%ux%u_%016llx_%016llx_%u",
            info.width,
            info.height,
            static_cast<unsigned long long>(info.tex_hash),
            static_cast<unsigned long long>(info.tlut_hash),
            static_cast<unsigned>(info.gx_format)
        );
    } else {
        std::snprintf(
            buf,
            sizeof(buf),
            "tex1_%ux%u_%016llx_%u",
            info.width,
            info.height,
            static_cast<unsigned long long>(info.tex_hash),
            static_cast<unsigned>(info.gx_format)
        );
    }
    std::string out(buf);
    if (info.mip_level > 0u) {
        out += "_mip" + std::to_string(info.mip_level);
    }
    out += ".";
    out += info.extension.empty() ? "png" : info.extension;
    return out;
}

bool VjHdTexturePack::register_entry(const HdPackIndexEntry& entry) {
    if (!entry.info.valid) {
        return false;
    }
    HdPackIndexEntry e = entry;
    e.lookup_key = make_lookup_key(
        e.info.width, e.info.height, e.info.gx_format,
        e.info.tex_hash, e.info.tlut_hash, e.info.has_tlut
    );
    index_[e.lookup_key] = std::move(e);
    return true;
}

HdPackScanReport VjHdTexturePack::scan_directory(const std::filesystem::path& root_dir) {
    HdPackScanReport rep{};
    std::error_code ec;
    if (!std::filesystem::exists(root_dir, ec) || !std::filesystem::is_directory(root_dir, ec)) {
        return rep;
    }

    for (const auto& dir_entry : std::filesystem::recursive_directory_iterator(root_dir, ec)) {
        if (ec) {
            return rep;
        }
        if (!dir_entry.is_regular_file(ec)) {
            continue;
        }
        const std::string fname = dir_entry.path().filename().string();
        const auto parsed       = parse_dolphin_filename(fname);
        if (!parsed.valid) {
            ++rep.skipped_count;
            continue;
        }
        HdPackIndexEntry item{};
        item.info      = parsed;
        item.file_path = dir_entry.path();
        item.file_size = dir_entry.file_size(ec);
        register_entry(item);
        ++rep.indexed_count;
    }

    rep.ok = true;
    return rep;
}

const HdPackIndexEntry* VjHdTexturePack::find_replacement(const GcTextureFingerprint& fp) const noexcept {
    const auto it = index_.find(fp.lookup_key());
    if (it == index_.end()) {
        return nullptr;
    }
    return &it->second;
}

// ============================================================================
// VjHdTextureCache
// ============================================================================

VjHdTextureCache::VjHdTextureCache(size_t max_budget_bytes)
    : budget_bytes_(max_budget_bytes) {}

bool VjHdTextureCache::put(HdTextureSurface surface) {
    const size_t sz = surface.byte_size();
    if (sz == 0u || sz > budget_bytes_) {
        ++rejected_;
        return false;
    }

    const uint64_t key = surface.lookup_key;
    const auto existing = entries_.find(key);
    if (existing != entries_.end()) {
        used_bytes_ -= existing->second.surface.byte_size();
        lru_.erase(existing->second.lru_it);
        entries_.erase(existing);
    }

    while (used_bytes_ + sz > budget_bytes_ && !lru_.empty()) {
        const uint64_t victim = lru_.back();
        lru_.pop_back();
        const auto vit = entries_.find(victim);
        if (vit != entries_.end()) {
            used_bytes_ -= vit->second.surface.byte_size();
            entries_.erase(vit);
            ++evictions_;
        }
    }

    lru_.push_front(key);
    Node node{};
    node.surface = std::move(surface);
    node.lru_it  = lru_.begin();
    used_bytes_ += sz;
    entries_.emplace(key, std::move(node));
    return true;
}

const HdTextureSurface* VjHdTextureCache::get(uint64_t lookup_key) noexcept {
    const auto it = entries_.find(lookup_key);
    if (it == entries_.end()) {
        ++misses_;
        return nullptr;
    }
    ++hits_;
    lru_.splice(lru_.begin(), lru_, it->second.lru_it);
    return &it->second.surface;
}

bool VjHdTextureCache::erase(uint64_t lookup_key) noexcept {
    const auto it = entries_.find(lookup_key);
    if (it == entries_.end()) {
        return false;
    }
    used_bytes_ -= it->second.surface.byte_size();
    lru_.erase(it->second.lru_it);
    entries_.erase(it);
    return true;
}

void VjHdTextureCache::clear() noexcept {
    lru_.clear();
    entries_.clear();
    used_bytes_ = 0u;
    hits_       = 0u;
    misses_     = 0u;
    evictions_  = 0u;
    rejected_   = 0u;
}

HdTextureCacheStats VjHdTextureCache::stats() const noexcept {
    return HdTextureCacheStats{
        entries_.size(),
        used_bytes_,
        budget_bytes_,
        hits_,
        misses_,
        evictions_,
        rejected_
    };
}

} // namespace vj::gfx
