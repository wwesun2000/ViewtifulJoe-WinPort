#include "vj_iso_reader.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <unordered_map>

namespace fs = std::filesystem;

namespace vj::runtime {

namespace {

constexpr uint32_t kGameCubeMagic       = 0xC2339F3Du;
constexpr uint32_t kMinCacheChunkBytes  = 4u * 1024u;
constexpr uint32_t kMaxCacheChunkBytes  = 1024u * 1024u;

const IsoStreamReader* g_active_iso_reader = nullptr;

inline uint32_t read_be32_raw(const uint8_t* p) noexcept {
    return (static_cast<uint32_t>(p[0]) << 24) |
           (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8)  |
           static_cast<uint32_t>(p[3]);
}

std::string region_name_from_code(uint32_t code) {
    switch (code) {
        case 0u: return "NTSC-J";
        case 1u: return "NTSC-U";
        case 2u: return "PAL";
        case 4u: return "NTSC-K";
        default: return "UNKNOWN";
    }
}

void detect_boot_registers_from_entry(const Memory& mem, DolLoadInfo& info) {
    // Scan first 128 instructions of __start for lis + ori/addi initializations of r1, r2 (_SDA2_BASE_), r13 (_SDA_BASE_).
    std::unordered_map<uint32_t, uint32_t> hi_vals;
    std::unordered_map<uint32_t, uint32_t> resolved;
    for (uint32_t i = 0; i < 128u; ++i) {
        const uint32_t pc = info.entry_point + i * 4u;
        if (!mem.is_valid_range(pc, 4u)) break;
        const uint32_t insn = mem.read_u32(pc);
        const uint32_t op   = (insn >> 26) & 0x3Fu;
        const uint32_t rd   = (insn >> 21) & 0x1Fu;
        const uint32_t ra   = (insn >> 16) & 0x1Fu;
        const uint32_t imm  = insn & 0xFFFFu;
        if (op == 15u && ra == 0u) {
            hi_vals[rd] = imm << 16;
        } else if (op == 24u) {
            auto it = hi_vals.find(rd);
            if (it != hi_vals.end()) {
                resolved[ra] = it->second | imm;
            }
        } else if (op == 14u) {
            auto it = hi_vals.find(ra);
            if (it != hi_vals.end()) {
                const int32_t simm = static_cast<int32_t>(static_cast<int16_t>(imm));
                resolved[rd] = it->second + static_cast<uint32_t>(simm);
            }
        }
    }
    if (auto it = resolved.find(1u); it != resolved.end() && it->second >= kGcRamBase && it->second < kGcRamBase + kGcRamSize) {
        info.initial_sp = it->second;
    }
    if (auto it = resolved.find(2u); it != resolved.end()) {
        info.sda2_base = it->second;
    }
    if (auto it = resolved.find(13u); it != resolved.end()) {
        info.sda1_base = it->second;
    }
}

} // namespace

IsoStreamReader::~IsoStreamReader() {
    close();
}

void IsoStreamReader::set_active_instance(const IsoStreamReader* reader) {
    g_active_iso_reader = reader;
}

const IsoStreamReader* IsoStreamReader::active_instance() {
    return g_active_iso_reader;
}

std::string IsoStreamReader::normalize_gc_path(const std::string& p) {
    std::string out;
    out.reserve(p.size() + 2u);
    for (char c : p) {
        if (c == '\\') c = '/';
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    if (out.empty() || out[0] != '/') {
        out.insert(out.begin(), '/');
    }
    return out;
}

void IsoStreamReader::close() {
    if (g_active_iso_reader == this) {
        g_active_iso_reader = nullptr;
    }
    {
        std::lock_guard<std::mutex> lock(cache_mutex_);
        if (iso_stream_.is_open()) {
            iso_stream_.close();
        }
        chunk_cache_.clear();
        lru_order_.clear();
        cached_bytes_    = 0;
        cache_hits_      = 0;
        cache_misses_    = 0;
        cache_evictions_ = 0;
        rejected_reads_  = 0;
    }
    is_open_ = false;
    is_extracted_dir_ = false;
    iso_size_bytes_ = 0;
    base_path_.clear();
    game_id_.clear();
    game_title_.clear();
    revision_ = 0;
    region_code_ = 0;
    region_name_ = "unknown";
    apploader_date_.clear();
    dol_offset_ = 0;
    fst_offset_ = 0;
    fst_size_   = 0;
    fst_raw_.clear();
    files_.clear();
    path_index_.clear();
}

bool IsoStreamReader::open(const std::string& iso_or_dir_path, std::string& err_msg) {
    close();
    if (iso_or_dir_path.empty()) {
        err_msg = "ISO path is empty.";
        return false;
    }

    std::error_code ec;
    const fs::path p(iso_or_dir_path);
    if (!fs::exists(p, ec)) {
        err_msg = "ISO/directory path does not exist: " + iso_or_dir_path;
        return false;
    }

    bool ok = false;
    if (fs::is_directory(p, ec)) {
        const fs::path boot_p = p / "sys" / "boot.bin";
        const fs::path bi2_p  = p / "sys" / "bi2.bin";
        const fs::path app_p  = p / "sys" / "apploader.img";
        const fs::path fst_p  = p / "sys" / "fst.bin";
        if (!fs::exists(boot_p, ec) || !fs::exists(fst_p, ec)) {
            err_msg = "Directory missing sys/boot.bin or sys/fst.bin: " + iso_or_dir_path;
            return false;
        }
        auto read_whole = [](const fs::path& fp) -> std::vector<uint8_t> {
            std::ifstream in(fp, std::ios::binary);
            if (!in.is_open()) return {};
            return std::vector<uint8_t>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        };
        const auto boot_bytes = read_whole(boot_p);
        const auto bi2_bytes  = fs::exists(bi2_p, ec) ? read_whole(bi2_p) : std::vector<uint8_t>{};
        const auto app_bytes  = fs::exists(app_p, ec) ? read_whole(app_p) : std::vector<uint8_t>{};
        const auto fst_bytes  = read_whole(fst_p);
        is_extracted_dir_ = true;
        iso_size_bytes_   = 0;
        base_path_        = iso_or_dir_path;
        ok = parse_headers(boot_bytes, bi2_bytes, app_bytes, fst_bytes, err_msg);
    } else {
        std::ifstream iso(p, std::ios::binary);
        if (!iso.is_open()) {
            err_msg = "Failed to open ISO image: " + iso_or_dir_path;
            return false;
        }
        const uint64_t file_sz = static_cast<uint64_t>(fs::file_size(p, ec));
        if (ec || file_sz < 0x440ull) {
            err_msg = "File smaller than GameCube 0x440 boot header.";
            return false;
        }
        std::vector<uint8_t> boot_bytes(0x440u, 0u);
        iso.read(reinterpret_cast<char*>(boot_bytes.data()), static_cast<std::streamsize>(boot_bytes.size()));
        if (iso.gcount() < 0x440) {
            err_msg = "File smaller than GameCube 0x440 boot header.";
            return false;
        }
        std::vector<uint8_t> bi2_bytes(0x2000u, 0u);
        iso.seekg(0x440, std::ios::beg);
        iso.read(reinterpret_cast<char*>(bi2_bytes.data()), static_cast<std::streamsize>(bi2_bytes.size()));
        iso.clear();

        std::vector<uint8_t> app_hdr(0x20u, 0u);
        iso.seekg(0x2440, std::ios::beg);
        iso.read(reinterpret_cast<char*>(app_hdr.data()), static_cast<std::streamsize>(app_hdr.size()));
        iso.clear();

        const uint32_t fst_off = read_be32_raw(&boot_bytes[0x424]);
        const uint32_t fst_sz  = read_be32_raw(&boot_bytes[0x428]);
        if (fst_sz < 12u || fst_sz > 0x01000000u ||
            static_cast<uint64_t>(fst_off) > file_sz ||
            static_cast<uint64_t>(fst_sz) > file_sz - static_cast<uint64_t>(fst_off)) {
            err_msg = "Invalid FST offset or size in ISO header.";
            return false;
        }
        std::vector<uint8_t> fst_bytes(fst_sz, 0u);
        iso.seekg(static_cast<std::streamoff>(fst_off), std::ios::beg);
        iso.read(reinterpret_cast<char*>(fst_bytes.data()), static_cast<std::streamsize>(fst_sz));
        if (static_cast<uint32_t>(iso.gcount()) < fst_sz) {
            err_msg = "Short read while reading FST from ISO.";
            return false;
        }
        is_extracted_dir_ = false;
        iso_size_bytes_   = file_sz;
        base_path_        = iso_or_dir_path;
        ok = parse_headers(boot_bytes, bi2_bytes, app_hdr, fst_bytes, err_msg);
        if (ok) {
            std::lock_guard<std::mutex> lock(cache_mutex_);
            iso_stream_.open(p, std::ios::binary);
        }
    }

    if (ok) {
        set_active_instance(this);
    }
    return ok;
}

bool IsoStreamReader::parse_headers(
    const std::vector<uint8_t>& boot_bin,
    const std::vector<uint8_t>& bi2_bin,
    const std::vector<uint8_t>& app_hdr,
    const std::vector<uint8_t>& fst_bin,
    std::string& err_msg) {
    if (boot_bin.size() < 0x440u) {
        err_msg = "boot.bin shorter than 0x440 bytes.";
        return false;
    }
    const uint32_t magic = read_be32_raw(&boot_bin[0x1C]);
    if (magic != kGameCubeMagic) {
        err_msg = "Invalid GameCube magic word at 0x1C (expected 0xC2339F3D).";
        return false;
    }
    game_id_.assign(reinterpret_cast<const char*>(&boot_bin[0]), 6u);
    revision_ = boot_bin[7];

    // Bounded NUL-terminated internal title at 0x20..0x400
    size_t title_len = 0;
    while (title_len < 0x3E0u && boot_bin[0x20u + title_len] != 0u) {
        ++title_len;
    }
    game_title_.assign(reinterpret_cast<const char*>(&boot_bin[0x20]), title_len);

    dol_offset_ = read_be32_raw(&boot_bin[0x420]);
    fst_offset_ = read_be32_raw(&boot_bin[0x424]);
    fst_size_   = read_be32_raw(&boot_bin[0x428]);

    if (bi2_bin.size() >= 0x1Cu) {
        region_code_ = read_be32_raw(&bi2_bin[0x18]);
        region_name_ = region_name_from_code(region_code_);
    }
    if (app_hdr.size() >= 10u) {
        apploader_date_.assign(reinterpret_cast<const char*>(app_hdr.data()), 10u);
    }

    if (fst_bin.size() < 12u) {
        err_msg = "FST buffer too small.";
        return false;
    }
    fst_raw_ = fst_bin;
    if (fst_size_ == 0u) {
        fst_size_ = static_cast<uint32_t>(fst_raw_.size());
    }
    const uint32_t num_entries   = read_be32_raw(&fst_bin[8]);
    const uint64_t str_table_off64 = static_cast<uint64_t>(num_entries) * 12ull;
    if (num_entries == 0u || str_table_off64 > fst_bin.size()) {
        err_msg = "Corrupted FST entry count or string table offset.";
        return false;
    }
    const size_t str_table_off = static_cast<size_t>(str_table_off64);

    std::vector<std::pair<uint32_t, std::string>> dir_stack;
    dir_stack.emplace_back(num_entries, "");

    for (uint32_t idx = 1u; idx < num_entries; ++idx) {
        while (!dir_stack.empty() && idx >= dir_stack.back().first) {
            dir_stack.pop_back();
        }
        const uint8_t* ent = &fst_bin[static_cast<size_t>(idx) * 12u];
        const bool is_dir = (ent[0] != 0u);
        const uint32_t name_off = (static_cast<uint32_t>(ent[1]) << 16) |
                                  (static_cast<uint32_t>(ent[2]) << 8)  |
                                  static_cast<uint32_t>(ent[3]);
        const uint32_t offset_or_parent = read_be32_raw(&ent[4]);
        const uint32_t size_or_next     = read_be32_raw(&ent[8]);

        std::string name;
        if (static_cast<uint64_t>(name_off) < fst_bin.size() - str_table_off) {
            for (size_t k = str_table_off + static_cast<size_t>(name_off); k < fst_bin.size(); ++k) {
                const char c = static_cast<char>(fst_bin[k]);
                if (c == '\0') break;
                name.push_back(c);
            }
        }
        const std::string parent = dir_stack.empty() ? "" : dir_stack.back().second;
        const std::string full_path = parent + "/" + name;
        if (is_dir) {
            const uint32_t dir_end = (std::min)(size_or_next, num_entries);
            dir_stack.emplace_back(dir_end, full_path);
        } else {
            IsoFileEntry fe{};
            fe.path        = full_path;
            fe.disc_offset = offset_or_parent;
            fe.size_bytes  = size_or_next;
            fe.is_dir      = false;
            path_index_[normalize_gc_path(full_path)] = files_.size();
            files_.push_back(std::move(fe));
        }
    }

    is_open_ = true;
    return true;
}

const IsoFileEntry* IsoStreamReader::find_file(const std::string& virtual_path) const {
    auto it = path_index_.find(normalize_gc_path(virtual_path));
    if (it == path_index_.end()) return nullptr;
    return &files_[it->second];
}

int32_t IsoStreamReader::find_entrynum(const std::string& virtual_path) const {
    auto it = path_index_.find(normalize_gc_path(virtual_path));
    if (it == path_index_.end()) return -1;
    return static_cast<int32_t>(it->second);
}

const IsoFileEntry* IsoStreamReader::get_file_by_entrynum(int32_t entrynum) const {
    if (entrynum < 0 || static_cast<size_t>(entrynum) >= files_.size()) return nullptr;
    return &files_[static_cast<size_t>(entrynum)];
}

std::vector<std::string> IsoStreamReader::list_files(const std::string& filter, size_t limit) const {
    std::string needle = filter;
    for (char& c : needle) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

    std::vector<std::string> out;
    out.reserve((std::min)(limit, files_.size()));
    for (const auto& f : files_) {
        if (!needle.empty()) {
            std::string hay = f.path;
            for (char& c : hay) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (hay.find(needle) == std::string::npos) continue;
        }
        out.push_back(f.path);
        if (out.size() >= limit) break;
    }
    return out;
}

IsoCacheStats IsoStreamReader::cache_stats() const {
    std::lock_guard<std::mutex> lock(cache_mutex_);
    IsoCacheStats s{};
    s.hits           = cache_hits_;
    s.misses         = cache_misses_;
    s.evictions      = cache_evictions_;
    s.rejected_reads = rejected_reads_;
    s.cached_chunks  = chunk_cache_.size();
    s.cached_bytes   = cached_bytes_;
    s.chunk_size     = chunk_size_bytes_;
    s.max_chunks     = max_cached_chunks_;
    return s;
}

void IsoStreamReader::clear_cache() const {
    std::lock_guard<std::mutex> lock(cache_mutex_);
    chunk_cache_.clear();
    lru_order_.clear();
    cached_bytes_ = 0;
}

void IsoStreamReader::configure_cache(uint32_t chunk_size_bytes, size_t max_cached_chunks) {
    std::lock_guard<std::mutex> lock(cache_mutex_);
    chunk_size_bytes_  = std::clamp(chunk_size_bytes, kMinCacheChunkBytes, kMaxCacheChunkBytes);
    max_cached_chunks_ = (max_cached_chunks == 0u) ? 1u : max_cached_chunks;
    chunk_cache_.clear();
    lru_order_.clear();
    cached_bytes_ = 0;
}

const std::vector<uint8_t>* IsoStreamReader::get_or_load_chunk_locked(uint64_t chunk_index) const {
    auto it = chunk_cache_.find(chunk_index);
    if (it != chunk_cache_.end()) {
        lru_order_.splice(lru_order_.begin(), lru_order_, it->second.lru_it);
        ++cache_hits_;
        return &it->second.bytes;
    }

    const uint64_t chunk_offset = chunk_index * static_cast<uint64_t>(chunk_size_bytes_);
    if (chunk_offset >= iso_size_bytes_) {
        return nullptr;
    }
    const uint64_t remaining = iso_size_bytes_ - chunk_offset;
    const size_t to_read = static_cast<size_t>((std::min)(static_cast<uint64_t>(chunk_size_bytes_), remaining));

    if (!iso_stream_.is_open()) {
        iso_stream_.open(base_path_, std::ios::binary);
        if (!iso_stream_.is_open()) {
            return nullptr;
        }
    }
    iso_stream_.clear();
    iso_stream_.seekg(static_cast<std::streamoff>(chunk_offset), std::ios::beg);
    if (!iso_stream_.good()) {
        return nullptr;
    }

    std::vector<uint8_t> data(to_read, 0u);
    iso_stream_.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(to_read));
    const auto got = static_cast<size_t>(iso_stream_.gcount());
    if (got == 0u) {
        return nullptr;
    }
    data.resize(got);

    while (chunk_cache_.size() >= max_cached_chunks_ && !lru_order_.empty()) {
        const uint64_t victim_key = lru_order_.back();
        lru_order_.pop_back();
        auto vit = chunk_cache_.find(victim_key);
        if (vit != chunk_cache_.end()) {
            cached_bytes_ -= vit->second.bytes.size();
            chunk_cache_.erase(vit);
            ++cache_evictions_;
        }
    }

    lru_order_.push_front(chunk_index);
    const size_t data_sz = data.size();
    auto [ins_it, inserted] = chunk_cache_.emplace(
        chunk_index,
        CachedChunk{std::move(data), lru_order_.begin()});
    if (inserted) {
        cached_bytes_ += data_sz;
    }
    ++cache_misses_;
    return &ins_it->second.bytes;
}

std::vector<uint8_t> IsoStreamReader::read_slice(uint32_t disc_offset, uint32_t length) const {
    if (!is_open_ || is_extracted_dir_ || length == 0u) return {};

    // Guard against u32 offset+length wraparound and excessive single-read allocations.
    const uint64_t off64 = static_cast<uint64_t>(disc_offset);
    const uint64_t len64 = static_cast<uint64_t>(length);
    if (length > kMaxSingleReadBytes ||
        off64 + len64 > static_cast<uint64_t>((std::numeric_limits<uint32_t>::max)()) ||
        off64 >= iso_size_bytes_) {
        std::lock_guard<std::mutex> lock(cache_mutex_);
        ++rejected_reads_;
        return {};
    }

    const uint64_t effective_len = (std::min)(len64, iso_size_bytes_ - off64);
    std::vector<uint8_t> out(static_cast<size_t>(effective_len), 0u);

    std::lock_guard<std::mutex> lock(cache_mutex_);
    uint64_t cur_disc = off64;
    size_t   out_pos  = 0u;
    size_t   rem      = static_cast<size_t>(effective_len);

    while (rem > 0u) {
        const uint64_t chunk_idx    = cur_disc / static_cast<uint64_t>(chunk_size_bytes_);
        const size_t   in_chunk_off = static_cast<size_t>(cur_disc % static_cast<uint64_t>(chunk_size_bytes_));
        const std::vector<uint8_t>* chunk = get_or_load_chunk_locked(chunk_idx);
        if (!chunk || in_chunk_off >= chunk->size()) {
            out.resize(out_pos);
            break;
        }
        const size_t avail   = chunk->size() - in_chunk_off;
        const size_t to_copy = (std::min)(rem, avail);
        std::memcpy(out.data() + out_pos, chunk->data() + in_chunk_off, to_copy);
        cur_disc += static_cast<uint64_t>(to_copy);
        out_pos  += to_copy;
        rem      -= to_copy;
    }

    return out;
}

std::vector<uint8_t> IsoStreamReader::read_file(const std::string& virtual_path) const {
    const IsoFileEntry* fe = find_file(virtual_path);
    if (fe && !is_extracted_dir_) {
        return read_slice(fe->disc_offset, fe->size_bytes);
    }
    if (is_extracted_dir_) {
        std::string rel = fe ? fe->path : virtual_path;
        if (!rel.empty() && rel[0] == '/') rel.erase(0, 1);
        std::error_code ec;
        fs::path local_p = fs::path(base_path_) / rel;
        if (!fs::exists(local_p, ec)) {
            local_p = fs::path(base_path_) / "files" / rel;
        }
        if (fs::exists(local_p, ec)) {
            const uint64_t sz = static_cast<uint64_t>(fs::file_size(local_p, ec));
            if (ec || sz > kMaxSingleReadBytes) {
                std::lock_guard<std::mutex> lock(cache_mutex_);
                ++rejected_reads_;
                return {};
            }
            std::ifstream in(local_p, std::ios::binary);
            return std::vector<uint8_t>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        }
    }
    return {};
}

std::vector<uint8_t> IsoStreamReader::read_file_slice(int32_t entrynum, uint32_t offset, uint32_t length) const {
    const IsoFileEntry* fe = get_file_by_entrynum(entrynum);
    if (!fe || length == 0u) return {};

    // Guard against u32 wraparound, out-of-bounds start offset, or excessive allocation.
    const uint64_t off64  = static_cast<uint64_t>(offset);
    const uint64_t len64  = static_cast<uint64_t>(length);
    const uint64_t base64 = static_cast<uint64_t>(fe->disc_offset);
    if (length > kMaxSingleReadBytes ||
        off64 >= static_cast<uint64_t>(fe->size_bytes) ||
        off64 + len64 > static_cast<uint64_t>((std::numeric_limits<uint32_t>::max)()) ||
        (!is_extracted_dir_ && base64 + off64 > static_cast<uint64_t>((std::numeric_limits<uint32_t>::max)()))) {
        std::lock_guard<std::mutex> lock(cache_mutex_);
        ++rejected_reads_;
        return {};
    }

    if (!is_extracted_dir_) {
        const uint32_t avail   = fe->size_bytes - offset;
        const uint32_t to_read = (std::min)(length, avail);
        std::vector<uint8_t> out(length, 0u);
        if (to_read > 0u) {
            const auto part = read_slice(static_cast<uint32_t>(base64 + off64), to_read);
            if (!part.empty()) {
                std::memcpy(out.data(), part.data(), (std::min)(part.size(), out.size()));
            }
        }
        return out;
    }
    const auto full = read_file(fe->path);
    if (offset >= full.size()) {
        std::lock_guard<std::mutex> lock(cache_mutex_);
        ++rejected_reads_;
        return {};
    }
    std::vector<uint8_t> out(length, 0u);
    const size_t to_copy = (std::min)(static_cast<size_t>(length), full.size() - static_cast<size_t>(offset));
    std::memcpy(out.data(), full.data() + offset, to_copy);
    return out;
}

bool IsoStreamReader::load_main_dol_into_memory(Memory& mem, DolLoadInfo& out_info, std::string& err_msg) const {
    out_info = DolLoadInfo{};
    if (!is_open_) {
        err_msg = "ISO is not mounted.";
        return false;
    }

    std::vector<uint8_t> dol_bytes;
    if (is_extracted_dir_) {
        const fs::path dp = fs::path(base_path_) / "sys" / "main.dol";
        std::ifstream in(dp, std::ios::binary);
        if (!in.is_open()) {
            err_msg = "Extracted directory missing sys/main.dol";
            return false;
        }
        dol_bytes.assign((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    } else {
        const auto hdr = read_slice(dol_offset_, 0x100u);
        if (hdr.size() < 0x100u) {
            err_msg = "Failed to read 0x100-byte main.dol header.";
            return false;
        }
        uint64_t max_end = 0x100ull;
        for (int i = 0; i < 18; ++i) {
            const uint32_t off = read_be32_raw(&hdr[static_cast<size_t>(i) * 4u]);
            const uint32_t sz  = read_be32_raw(&hdr[0x90u + static_cast<size_t>(i) * 4u]);
            if (sz > 0u) {
                const uint64_t sec_end = static_cast<uint64_t>(off) + static_cast<uint64_t>(sz);
                if (sec_end > kMaxSingleReadBytes) {
                    err_msg = "DOL section size exceeds safety limit.";
                    return false;
                }
                if (sec_end > max_end) {
                    max_end = sec_end;
                }
            }
        }
        dol_bytes = read_slice(dol_offset_, static_cast<uint32_t>(max_end));
    }

    if (dol_bytes.size() < 0x100u) {
        err_msg = "Truncated main.dol image.";
        return false;
    }

    mem.invalidate_code();
    out_info.bss_addr    = read_be32_raw(&dol_bytes[0xD8]);
    out_info.bss_size    = read_be32_raw(&dol_bytes[0xDC]);
    out_info.entry_point = read_be32_raw(&dol_bytes[0xE0]);

    // Zero BSS span BEFORE loading initialized DOL sections so embedded .sdata sections
    // (such as GVFJ08's 0x80338440..0x80338EE0 inside the 0x80258B00..0x803394F0 BSS range)
    // are preserved, matching GameCube apploader semantics.
    if (out_info.bss_size > 0u && mem.is_valid_range(out_info.bss_addr, out_info.bss_size)) {
        mem.zero_range(out_info.bss_addr, out_info.bss_size);
    }

    uint32_t min_text = (std::numeric_limits<uint32_t>::max)();
    uint32_t max_text = 0u;

    for (int i = 0; i < 18; ++i) {
        const uint32_t off   = read_be32_raw(&dol_bytes[static_cast<size_t>(i) * 4u]);
        const uint32_t vaddr = read_be32_raw(&dol_bytes[0x48u + static_cast<size_t>(i) * 4u]);
        const uint32_t sz    = read_be32_raw(&dol_bytes[0x90u + static_cast<size_t>(i) * 4u]);
        if (sz == 0u) continue;
        if (static_cast<uint64_t>(off) > dol_bytes.size() ||
            static_cast<uint64_t>(sz) > dol_bytes.size() - static_cast<uint64_t>(off)) {
            err_msg = "DOL section out of bounds.";
            return false;
        }
        if (!mem.write_bytes(vaddr, &dol_bytes[off], sz)) {
            err_msg = "Failed to map DOL section into GameCube MEM1.";
            return false;
        }
        const bool is_text = (i < 7);
        DolSectionInfo sec{};
        sec.name        = (is_text ? "text" : "data") + std::to_string(is_text ? i : (i - 7));
        sec.is_text     = is_text;
        sec.file_offset = off;
        sec.vaddr       = vaddr;
        sec.size        = sz;
        out_info.sections.push_back(std::move(sec));
        if (is_text) {
            min_text = (std::min)(min_text, vaddr);
            max_text = (std::max)(max_text, vaddr + sz);
        }
    }

    if (min_text < max_text) {
        out_info.text_lo = min_text;
        out_info.text_hi = max_text;
    }

    // Copy disc FST into high MEM1 (below reserved HLE scratch 0x817C0000) and set ArenaHi below it
    uint32_t arena_hi = 0x817B0000u;
    uint32_t fst_va   = 0u;
    if (!fst_raw_.empty() && fst_raw_.size() <= 0x00100000u) {
        const uint32_t fst_aligned = (static_cast<uint32_t>(fst_raw_.size()) + 0x1Fu) & ~0x1Fu;
        fst_va   = (0x817B0000u - fst_aligned) & ~0x1Fu;
        arena_hi = fst_va;
        mem.write_bytes(fst_va, fst_raw_.data(), fst_raw_.size());
    }
    out_info.fst_mem_addr = fst_va;
    out_info.arena_hi     = arena_hi;

    // Standard GameCube OS low-RAM hardware boot descriptors (architectural, game-independent).
    const uint32_t arena_lo = (out_info.bss_addr + out_info.bss_size + 0x1Fu) & ~0x1Fu;
    mem.write_bytes(0x80000000u, game_id_.data(), (std::min)(game_id_.size(), static_cast<size_t>(6u)));
    mem.write_u32(0x8000001Cu, kGameCubeMagic);
    mem.write_u32(0x80000020u, 0x0D15EA5Eu); // Boot magic
    mem.write_u32(0x80000024u, 0x00000001u); // Version
    mem.write_u32(0x80000028u, kGcRamSize);  // Physical MEM1 = 24 MB
    mem.write_u32(0x8000002Cu, 0x00000001u); // Console type = retail
    mem.write_u32(0x80000030u, arena_lo);
    mem.write_u32(0x80000034u, arena_hi);
    mem.write_u32(0x80000038u, fst_va);      // FST location in MEM1
    mem.write_u32(0x8000003Cu, static_cast<uint32_t>(fst_raw_.size())); // FST max/actual size
    mem.write_u32(0x800000CCu, (region_code_ == 2u) ? 1u : 0u); // TV mode: 0=NTSC, 1=PAL
    mem.write_u32(0x800000F0u, kGcRamSize);  // Simulated MEM1 = 24 MB
    mem.write_u32(0x800000F8u, 162000000u);  // Bus clock = 162 MHz
    mem.write_u32(0x800000FCu, 486000000u);  // Core clock = 486 MHz

    detect_boot_registers_from_entry(mem, out_info);
    return true;
}

ngc::GameIsoBindingConfig IsoStreamReader::build_iso_binding_config(const DolLoadInfo& dol_info) const {
    ngc::GameIsoBindingConfig cfg{};
    if (game_id_ == "GVFJ08") {
        cfg.game_id    = "GVFJ08";
        cfg.game_title = "Viewtiful Joe Revival (Japan)";
    } else if (game_id_ == "GVJJ08") {
        cfg.game_id    = "GVJJ08";
        cfg.game_title = "Viewtiful Joe (Japan)";
    } else if (game_id_ == "GVJE08") {
        cfg.game_id    = "GVJE08";
        cfg.game_title = "Viewtiful Joe (USA)";
    } else if (game_id_ == "GVJP08") {
        cfg.game_id    = "GVJP08";
        cfg.game_title = "Viewtiful Joe (Europe)";
    } else {
        cfg.game_id    = game_id_.empty() ? std::string_view("GVFJ08") : std::string_view(game_id_);
        cfg.game_title = game_title_.empty() ? std::string_view("Viewtiful Joe") : std::string_view(game_title_);
    }
    if (dol_info.text_lo != 0u && dol_info.text_hi > dol_info.text_lo) {
        cfg.text_section_start = dol_info.text_lo;
        cfg.text_section_end   = dol_info.text_hi;
    }
    return cfg;
}

std::string IsoStreamReader::auto_detect_iso_in_dir(const std::string& dir_path) {
    std::error_code ec;
    auto scan_one = [&](const fs::path& dir) -> std::string {
        if (!fs::is_directory(dir, ec)) return "";
        std::string best;
        uint64_t best_size = 0;
        for (const auto& entry : fs::directory_iterator(dir, ec)) {
            if (!entry.is_regular_file(ec)) continue;
            std::string ext = entry.path().extension().string();
            for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (ext == ".iso" || ext == ".gcm") {
                const uint64_t sz = static_cast<uint64_t>(entry.file_size(ec));
                if (sz >= best_size) {
                    best_size = sz;
                    best = entry.path().string();
                }
            }
        }
        return best;
    };

    if (!dir_path.empty()) {
        return scan_one(fs::path(dir_path));
    }

    fs::path cur = fs::current_path(ec);
    for (int depth = 0; depth < 5 && !cur.empty(); ++depth) {
        std::string found = scan_one(cur);
        if (!found.empty()) return found;
        if (!cur.has_parent_path() || cur.parent_path() == cur) break;
        cur = cur.parent_path();
    }
    return "";
}

} // namespace vj::runtime
