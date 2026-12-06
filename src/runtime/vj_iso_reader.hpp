#pragma once

#include "ngc_game_adapter.hpp"
#include "vj_ppc_runtime.hpp"

#include <cstddef>
#include <cstdint>
#include <fstream>
#include <list>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace vj::runtime {

struct IsoFileEntry {
    std::string path;
    uint32_t    disc_offset = 0;
    uint32_t    size_bytes  = 0;
    bool        is_dir      = false;
};

struct DolSectionInfo {
    std::string name;
    bool        is_text     = false;
    uint32_t    file_offset = 0;
    uint32_t    vaddr       = 0;
    uint32_t    size        = 0;
};

struct DolLoadInfo {
    uint32_t                    entry_point  = 0;
    uint32_t                    bss_addr     = 0;
    uint32_t                    bss_size     = 0;
    uint32_t                    text_lo      = 0;
    uint32_t                    text_hi      = 0;
    uint32_t                    initial_sp   = 0x817FFF00u;
    uint32_t                    sda1_base    = 0;
    uint32_t                    sda2_base    = 0;
    uint32_t                    fst_mem_addr = 0;
    uint32_t                    arena_hi     = 0x817C0000u;
    std::vector<DolSectionInfo> sections;
};

struct IsoCacheStats {
    uint64_t hits           = 0;
    uint64_t misses         = 0;
    uint64_t evictions      = 0;
    uint64_t rejected_reads = 0;
    size_t   cached_chunks  = 0;
    size_t   cached_bytes   = 0;
    uint32_t chunk_size     = 0;
    size_t   max_chunks     = 0;
};

class IsoStreamReader {
public:
    static constexpr uint32_t kDefaultChunkSize       = 64u * 1024u;
    static constexpr size_t   kDefaultMaxCachedChunks = 64u;
    static constexpr uint32_t kMaxSingleReadBytes     = 64u * 1024u * 1024u;

    IsoStreamReader() = default;
    ~IsoStreamReader();

    IsoStreamReader(const IsoStreamReader&)            = delete;
    IsoStreamReader& operator=(const IsoStreamReader&) = delete;
    IsoStreamReader(IsoStreamReader&&)                 = delete;
    IsoStreamReader& operator=(IsoStreamReader&&)      = delete;

    bool open(const std::string& iso_or_dir_path, std::string& err_msg);
    void close();

    bool is_open() const noexcept { return is_open_; }
    const std::string& source_path() const noexcept { return base_path_; }
    uint64_t iso_size_bytes() const noexcept { return iso_size_bytes_; }
    const std::string& game_id() const noexcept { return game_id_; }
    const std::string& game_title() const noexcept { return game_title_; }
    uint8_t revision() const noexcept { return revision_; }
    uint32_t region_code() const noexcept { return region_code_; }
    const std::string& region_name() const noexcept { return region_name_; }
    const std::string& apploader_date() const noexcept { return apploader_date_; }
    uint32_t dol_offset() const noexcept { return dol_offset_; }
    uint32_t fst_offset() const noexcept { return fst_offset_; }
    uint32_t fst_size() const noexcept { return fst_size_; }
    const std::vector<uint8_t>& raw_fst() const noexcept { return fst_raw_; }
    size_t file_count() const noexcept { return files_.size(); }

    const IsoFileEntry* find_file(const std::string& virtual_path) const;
    int32_t find_entrynum(const std::string& virtual_path) const;
    const IsoFileEntry* get_file_by_entrynum(int32_t entrynum) const;
    std::vector<std::string> list_files(const std::string& filter, size_t limit) const;

    std::vector<uint8_t> read_slice(uint32_t disc_offset, uint32_t length) const;
    std::vector<uint8_t> read_file(const std::string& virtual_path) const;
    std::vector<uint8_t> read_file_slice(int32_t entrynum, uint32_t offset, uint32_t length) const;

    IsoCacheStats cache_stats() const;
    void clear_cache() const;
    void configure_cache(uint32_t chunk_size_bytes, size_t max_cached_chunks);

    bool load_main_dol_into_memory(Memory& mem, DolLoadInfo& out_info, std::string& err_msg) const;

    // Populates Card 4 (GameIsoBindingConfig) from the actual mounted ISO/DOL (zero hardcoded foreign addresses).
    ngc::GameIsoBindingConfig build_iso_binding_config(const DolLoadInfo& dol_info) const;

    static std::string auto_detect_iso_in_dir(const std::string& dir_path);
    static void set_active_instance(const IsoStreamReader* reader);
    static const IsoStreamReader* active_instance();

private:
    struct CachedChunk {
        std::vector<uint8_t>         bytes;
        std::list<uint64_t>::iterator lru_it;
    };

    static std::string normalize_gc_path(const std::string& p);
    bool parse_headers(const std::vector<uint8_t>& boot_bin,
                       const std::vector<uint8_t>& bi2_bin,
                       const std::vector<uint8_t>& app_hdr,
                       const std::vector<uint8_t>& fst_bin,
                       std::string& err_msg);
    const std::vector<uint8_t>* get_or_load_chunk_locked(uint64_t chunk_index) const;

    bool     is_open_          = false;
    bool     is_extracted_dir_ = false;
    uint64_t iso_size_bytes_   = 0;
    std::string base_path_;
    std::string game_id_;
    std::string game_title_;
    uint8_t  revision_         = 0;
    uint32_t region_code_      = 0;
    std::string region_name_   = "unknown";
    std::string apploader_date_;
    uint32_t dol_offset_       = 0;
    uint32_t fst_offset_       = 0;
    uint32_t fst_size_         = 0;
    std::vector<uint8_t>      fst_raw_;
    std::vector<IsoFileEntry> files_;
    std::unordered_map<std::string, size_t> path_index_;

    mutable std::mutex                               cache_mutex_;
    mutable std::ifstream                            iso_stream_;
    uint32_t                                         chunk_size_bytes_   = kDefaultChunkSize;
    size_t                                           max_cached_chunks_  = kDefaultMaxCachedChunks;
    mutable std::list<uint64_t>                      lru_order_;
    mutable std::unordered_map<uint64_t, CachedChunk> chunk_cache_;
    mutable size_t                                   cached_bytes_       = 0;
    mutable uint64_t                                 cache_hits_         = 0;
    mutable uint64_t                                 cache_misses_       = 0;
    mutable uint64_t                                 cache_evictions_    = 0;
    mutable uint64_t                                 rejected_reads_     = 0;
};

} // namespace vj::runtime
