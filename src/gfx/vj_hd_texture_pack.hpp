#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <list>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace vj::gfx {

struct DolphinTexNameInfo {
    bool        valid       = false;
    uint32_t    width       = 0u;
    uint32_t    height      = 0u;
    uint64_t    tex_hash    = 0u;
    uint64_t    tlut_hash   = 0u;
    bool        has_tlut    = false;
    uint8_t     gx_format   = 0u;
    uint8_t     mip_level   = 0u;
    std::string extension{}; // "png" or "dds"
};

struct GcTextureFingerprint {
    uint32_t width     = 0u;
    uint32_t height    = 0u;
    uint8_t  gx_format = 0u;
    uint64_t tex_hash  = 0u;
    uint64_t tlut_hash = 0u;
    bool     has_tlut  = false;

    [[nodiscard]] uint64_t lookup_key() const noexcept;
};

struct HdPackIndexEntry {
    DolphinTexNameInfo    info{};
    uint64_t              lookup_key = 0u;
    std::filesystem::path file_path{};
    uint64_t              file_size  = 0u;
};

struct HdPackScanReport {
    bool   ok            = false;
    size_t indexed_count = 0u;
    size_t skipped_count = 0u;
};

struct HdTextureSurface {
    uint64_t             lookup_key = 0u;
    uint32_t             width      = 0u;
    uint32_t             height     = 0u;
    std::vector<uint8_t> rgba8{}; // Raw RGBA8 pixel buffer (width * height * 4)

    [[nodiscard]] size_t byte_size() const noexcept { return rgba8.size(); }
};

struct HdTextureCacheStats {
    size_t   entry_count  = 0u;
    size_t   used_bytes   = 0u;
    size_t   budget_bytes = 0u;
    uint64_t hits         = 0u;
    uint64_t misses       = 0u;
    uint64_t evictions    = 0u;
    uint64_t rejected     = 0u;
};

class VjHdTexturePack {
public:
    // Parses Dolphin-style names:
    //   tex1_<W>x<H>_<hash>_<fmt>.png
    //   tex1_<W>x<H>_<hash>_<tlut>_<fmt>.png
    //   (optional _mip<N>, .png or .dds)
    [[nodiscard]] static DolphinTexNameInfo parse_dolphin_filename(std::string_view filename);
    [[nodiscard]] static std::string format_dolphin_filename(const DolphinTexNameInfo& info);

    // Fast deterministic 64-bit GameCube texture content fingerprinter
    [[nodiscard]] static uint64_t hash_bytes_64(std::span<const uint8_t> bytes) noexcept;
    [[nodiscard]] static GcTextureFingerprint fingerprint_gc_texture(
        uint32_t width,
        uint32_t height,
        uint8_t gx_format,
        std::span<const uint8_t> tex_bytes,
        std::span<const uint8_t> tlut_bytes = {}
    ) noexcept;

    [[nodiscard]] static uint64_t make_lookup_key(
        uint32_t width,
        uint32_t height,
        uint8_t gx_format,
        uint64_t tex_hash,
        uint64_t tlut_hash,
        bool has_tlut
    ) noexcept;

    // Scans a custom texture pack directory and builds the hash index
    HdPackScanReport scan_directory(const std::filesystem::path& root_dir);
    bool register_entry(const HdPackIndexEntry& entry);
    [[nodiscard]] const HdPackIndexEntry* find_replacement(const GcTextureFingerprint& fp) const noexcept;
    void clear_index() noexcept { index_.clear(); }
    [[nodiscard]] size_t indexed_count() const noexcept { return index_.size(); }

private:
    std::unordered_map<uint64_t, HdPackIndexEntry> index_{};
};

// Bounded-memory LRU cache for decoded HD RGBA8 textures
class VjHdTextureCache {
public:
    explicit VjHdTextureCache(size_t max_budget_bytes);

    static VjHdTextureCache with_max_mb(uint32_t max_mb) {
        return VjHdTextureCache(static_cast<size_t>(max_mb) * 1024u * 1024u);
    }

    bool put(HdTextureSurface surface);
    [[nodiscard]] const HdTextureSurface* get(uint64_t lookup_key) noexcept;
    bool erase(uint64_t lookup_key) noexcept;
    void clear() noexcept;
    [[nodiscard]] HdTextureCacheStats stats() const noexcept;

private:
    struct Node {
        HdTextureSurface              surface{};
        std::list<uint64_t>::iterator lru_it{};
    };

    size_t                                  budget_bytes_ = 0u;
    size_t                                  used_bytes_   = 0u;
    std::list<uint64_t>                     lru_{};
    std::unordered_map<uint64_t, Node>      entries_{};
    uint64_t                                hits_         = 0u;
    uint64_t                                misses_       = 0u;
    uint64_t                                evictions_    = 0u;
    uint64_t                                rejected_     = 0u;
};

} // namespace vj::gfx
