#include "vj_dvd_fst_vfs.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <limits>

namespace vj::runtime {

namespace {

constexpr size_t kFstEntryBytes = 12u;

inline uint32_t read_u32_be(const uint8_t* p) noexcept {
    return (static_cast<uint32_t>(p[0]) << 24u) |
           (static_cast<uint32_t>(p[1]) << 16u) |
           (static_cast<uint32_t>(p[2]) << 8u)  |
           static_cast<uint32_t>(p[3]);
}

inline std::string to_lower_ascii(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    return out;
}

} // namespace

void VjDvdFstVfs::reset() {
    entries_.clear();
    path_to_entry_.clear();
    overrides_.clear();
    queue_.clear();
    next_request_id_ = 1u;
    stats_           = VfsStats{};
}

std::string VjDvdFstVfs::normalize_path(std::string_view raw_path) {
    std::string s;
    s.reserve(raw_path.size() + 1u);
    bool prev_slash = false;
    for (char c : raw_path) {
        char norm = (c == '\\') ? '/' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (norm == '/') {
            if (!prev_slash) {
                s.push_back('/');
                prev_slash = true;
            }
        } else {
            s.push_back(norm);
            prev_slash = false;
        }
    }
    if (s.empty() || s.front() != '/') {
        s.insert(s.begin(), '/');
    }
    while (s.size() > 1u && s.back() == '/') {
        s.pop_back();
    }
    return s;
}

bool VjDvdFstVfs::parse_fst(std::span<const uint8_t> fst_bytes, std::string& err_msg) {
    err_msg.clear();
    entries_.clear();
    path_to_entry_.clear();

    if (fst_bytes.size() < kFstEntryBytes) {
        err_msg = "FST buffer smaller than root entry (12 bytes)";
        return false;
    }

    const uint8_t root_flag = fst_bytes[0];
    if (root_flag != 1u) {
        err_msg = "FST root entry must be a directory (flag == 1)";
        return false;
    }

    const uint32_t total_entries = read_u32_be(fst_bytes.data() + 8u);
    if (total_entries == 0u || total_entries > 100000u) {
        err_msg = "Invalid FST entry count";
        return false;
    }

    const size_t table_bytes = static_cast<size_t>(total_entries) * kFstEntryBytes;
    if (table_bytes > fst_bytes.size()) {
        err_msg = "FST entry table exceeds buffer size";
        return false;
    }

    const uint8_t* str_table     = fst_bytes.data() + table_bytes;
    const size_t   str_table_len = fst_bytes.size() - table_bytes;

    auto read_name = [&](uint32_t name_off, std::string& out_name) -> bool {
        if (name_off >= str_table_len) {
            return false;
        }
        size_t end = name_off;
        while (end < str_table_len && str_table[end] != 0u) {
            ++end;
        }
        if (end >= str_table_len) {
            return false;
        }
        out_name.assign(reinterpret_cast<const char*>(str_table + name_off), end - name_off);
        return true;
    };

    entries_.reserve(total_entries);
    struct DirFrame {
        std::string path;
        uint32_t    next_index;
    };
    std::vector<DirFrame> dir_stack;
    dir_stack.push_back({ "/", total_entries });

    FstEntry root{};
    root.entrynum    = 0;
    root.name        = "";
    root.full_path   = "/";
    root.is_dir      = true;
    root.disc_offset = 0u;
    root.size_bytes  = total_entries;
    entries_.push_back(root);
    path_to_entry_["/"] = 0;

    for (uint32_t i = 1u; i < total_entries; ++i) {
        while (dir_stack.size() > 1u && i >= dir_stack.back().next_index) {
            dir_stack.pop_back();
        }

        const uint8_t* raw = fst_bytes.data() + static_cast<size_t>(i) * kFstEntryBytes;
        const uint8_t  flags = raw[0];
        const uint32_t name_off = read_u32_be(raw) & 0x00FFFFFFu;
        const uint32_t field1   = read_u32_be(raw + 4u);
        const uint32_t field2   = read_u32_be(raw + 8u);

        if (flags != 0u && flags != 1u) {
            err_msg = "Invalid FST entry flag";
            entries_.clear();
            path_to_entry_.clear();
            return false;
        }

        std::string name;
        if (!read_name(name_off, name) || name.empty()) {
            err_msg = "Invalid or unterminated FST entry name";
            entries_.clear();
            path_to_entry_.clear();
            return false;
        }

        const std::string& parent_path = dir_stack.back().path;
        std::string full = (parent_path == "/") ? ("/" + name) : (parent_path + "/" + name);

        FstEntry e{};
        e.entrynum    = static_cast<int32_t>(i);
        e.name        = name;
        e.full_path   = full;
        e.is_dir      = (flags == 1u);
        e.disc_offset = field1;
        e.size_bytes  = field2;

        if (e.is_dir) {
            if (field2 <= i || field2 > total_entries) {
                err_msg = "Invalid FST directory next_index range";
                entries_.clear();
                path_to_entry_.clear();
                return false;
            }
            dir_stack.push_back({ full, field2 });
        }

        const std::string norm = normalize_path(full);
        path_to_entry_[norm] = static_cast<int32_t>(i);
        entries_.push_back(std::move(e));
    }

    return true;
}

bool VjDvdFstVfs::mount_mod_overlay(const std::filesystem::path& overlay_root, int32_t priority, std::string& err_msg) {
    err_msg.clear();
    std::error_code ec;
    if (!std::filesystem::exists(overlay_root, ec) || !std::filesystem::is_directory(overlay_root, ec)) {
        err_msg = "Mod overlay directory does not exist";
        return false;
    }

    for (const auto& entry : std::filesystem::recursive_directory_iterator(overlay_root, ec)) {
        if (ec) {
            err_msg = "Error traversing mod overlay directory";
            return false;
        }
        if (!entry.is_regular_file(ec)) {
            continue;
        }
        const auto rel = std::filesystem::relative(entry.path(), overlay_root, ec);
        if (ec) {
            continue;
        }
        const std::string norm = normalize_path(rel.generic_string());
        const auto fsize = entry.file_size(ec);
        if (ec || fsize > static_cast<uintmax_t>(std::numeric_limits<uint32_t>::max())) {
            continue;
        }

        auto it = overrides_.find(norm);
        if (it != overrides_.end() && it->second.priority > priority) {
            continue;
        }

        OverrideEntry ov{};
        ov.priority       = priority;
        ov.is_file_backed = true;
        ov.host_path      = entry.path();
        ov.size_bytes     = static_cast<uint32_t>(fsize);
        overrides_[norm]  = std::move(ov);
    }
    return true;
}

bool VjDvdFstVfs::add_memory_override(std::string_view virtual_path, std::vector<uint8_t> payload, int32_t priority) {
    const std::string norm = normalize_path(virtual_path);
    if (norm == "/") {
        return false;
    }
    auto it = overrides_.find(norm);
    if (it != overrides_.end() && it->second.priority > priority) {
        return false;
    }
    OverrideEntry ov{};
    ov.priority       = priority;
    ov.is_file_backed = false;
    ov.size_bytes     = static_cast<uint32_t>(payload.size());
    ov.memory_bytes   = std::move(payload);
    overrides_[norm]  = std::move(ov);
    return true;
}

bool VjDvdFstVfs::remove_override(std::string_view virtual_path) {
    return overrides_.erase(normalize_path(virtual_path)) > 0u;
}

void VjDvdFstVfs::clear_overrides() {
    overrides_.clear();
}

int32_t VjDvdFstVfs::path_to_entrynum(std::string_view virtual_path) const {
    const auto it = path_to_entry_.find(normalize_path(virtual_path));
    return (it == path_to_entry_.end()) ? -1 : it->second;
}

VfsResolvedEntry VjDvdFstVfs::resolve_path(std::string_view virtual_path) const {
    VfsResolvedEntry out{};
    const std::string norm = normalize_path(virtual_path);

    const auto ov_it = overrides_.find(norm);
    const auto fst_it = path_to_entry_.find(norm);

    if (fst_it != path_to_entry_.end()) {
        const auto& e      = entries_[static_cast<size_t>(fst_it->second)];
        out.found          = true;
        out.entrynum       = e.entrynum;
        out.canonical_path = e.full_path;
        out.is_dir         = e.is_dir;
        out.disc_offset    = e.disc_offset;
        out.size_bytes     = e.size_bytes;
    }

    if (ov_it != overrides_.end() && !out.is_dir) {
        out.found             = true;
        out.is_overridden     = true;
        out.override_priority = ov_it->second.priority;
        out.size_bytes        = ov_it->second.size_bytes;
        if (out.canonical_path.empty()) {
            out.canonical_path = norm;
        }
    }
    return out;
}

VfsResolvedEntry VjDvdFstVfs::resolve_entrynum(int32_t entrynum) const {
    if (entrynum < 0 || static_cast<size_t>(entrynum) >= entries_.size()) {
        return VfsResolvedEntry{};
    }
    return resolve_path(entries_[static_cast<size_t>(entrynum)].full_path);
}

std::vector<std::string> VjDvdFstVfs::list_paths(std::string_view prefix) const {
    const std::string norm_prefix = prefix.empty() ? std::string{} : to_lower_ascii(prefix);
    std::vector<std::string> out;
    for (const auto& e : entries_) {
        if (e.is_dir) {
            continue;
        }
        if (norm_prefix.empty() || to_lower_ascii(e.full_path).rfind(norm_prefix, 0u) == 0u) {
            out.push_back(e.full_path);
        }
    }
    return out;
}

DvdReadResult VjDvdFstVfs::execute_read_now(
    uint64_t req_id,
    int32_t entrynum,
    const std::string& norm_path,
    uint32_t offset,
    uint32_t length
) {
    DvdReadResult res{};
    res.request_id = req_id;
    res.entrynum   = entrynum;

    // 1. Check non-destructive mod override first
    const auto ov_it = overrides_.find(norm_path);
    if (ov_it != overrides_.end()) {
        const auto& ov = ov_it->second;
        if (offset > ov.size_bytes) {
            res.state = DvdRequestState::Error;
            res.error = "Read offset exceeds override file size";
            ++stats_.failed_reads;
            return res;
        }
        const uint32_t avail = ov.size_bytes - offset;
        const uint32_t to_read = (length == 0u) ? avail : std::min(length, avail);
        res.data.resize(to_read);

        if (ov.is_file_backed) {
            std::ifstream ifs(ov.host_path, std::ios::binary);
            if (!ifs) {
                res.state = DvdRequestState::Error;
                res.error = "Failed to open mod overlay file";
                ++stats_.failed_reads;
                return res;
            }
            ifs.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
            if (to_read > 0u) {
                ifs.read(reinterpret_cast<char*>(res.data.data()), static_cast<std::streamsize>(to_read));
                if (!ifs) {
                    res.state = DvdRequestState::Error;
                    res.error = "Failed reading bytes from mod overlay file";
                    ++stats_.failed_reads;
                    return res;
                }
            }
        } else if (to_read > 0u) {
            std::copy_n(ov.memory_bytes.begin() + static_cast<std::ptrdiff_t>(offset), to_read, res.data.begin());
        }

        res.state         = DvdRequestState::Completed;
        res.from_override = true;
        ++stats_.completed_reads;
        ++stats_.override_hits;
        stats_.total_bytes += to_read;
        return res;
    }

    // 2. Fallback to base FST + disc reader
    if (entrynum < 0 || static_cast<size_t>(entrynum) >= entries_.size()) {
        res.state = DvdRequestState::Error;
        res.error = "Invalid FST entrynum";
        ++stats_.failed_reads;
        return res;
    }
    const auto& entry = entries_[static_cast<size_t>(entrynum)];
    if (entry.is_dir) {
        res.state = DvdRequestState::Error;
        res.error = "Cannot read directory entry";
        ++stats_.failed_reads;
        return res;
    }
    if (offset > entry.size_bytes) {
        res.state = DvdRequestState::Error;
        res.error = "Read offset exceeds FST file size";
        ++stats_.failed_reads;
        return res;
    }
    const uint32_t avail   = entry.size_bytes - offset;
    const uint32_t to_read = (length == 0u) ? avail : std::min(length, avail);
    if (!base_reader_) {
        res.state = DvdRequestState::Error;
        res.error = "No base disc reader configured";
        ++stats_.failed_reads;
        return res;
    }
    if (!base_reader_(entry.disc_offset + offset, to_read, res.data)) {
        res.state = DvdRequestState::Error;
        res.error = "Base disc reader returned error";
        ++stats_.failed_reads;
        return res;
    }

    res.state         = DvdRequestState::Completed;
    res.from_override = false;
    ++stats_.completed_reads;
    ++stats_.base_disc_hits;
    stats_.total_bytes += res.data.size();
    return res;
}

DvdReadResult VjDvdFstVfs::sync_read(int32_t entrynum, uint32_t offset, uint32_t length) {
    if (entrynum < 0 || static_cast<size_t>(entrynum) >= entries_.size()) {
        DvdReadResult res{};
        res.entrynum = entrynum;
        res.state    = DvdRequestState::Error;
        res.error    = "Invalid FST entrynum";
        ++stats_.failed_reads;
        return res;
    }
    const std::string norm = normalize_path(entries_[static_cast<size_t>(entrynum)].full_path);
    return execute_read_now(0u, entrynum, norm, offset, length);
}

DvdReadResult VjDvdFstVfs::sync_read_path(std::string_view virtual_path, uint32_t offset, uint32_t length) {
    const std::string norm = normalize_path(virtual_path);
    const int32_t entrynum = path_to_entrynum(norm);
    return execute_read_now(0u, entrynum, norm, offset, length);
}

uint64_t VjDvdFstVfs::enqueue_read(
    int32_t entrynum,
    uint32_t offset,
    uint32_t length,
    int32_t priority,
    DvdReadCallback cb
) {
    std::string norm;
    if (entrynum >= 0 && static_cast<size_t>(entrynum) < entries_.size()) {
        norm = normalize_path(entries_[static_cast<size_t>(entrynum)].full_path);
    }

    QueuedRequest req{};
    req.request_id      = next_request_id_++;
    req.entrynum        = entrynum;
    req.normalized_path = std::move(norm);
    req.offset          = offset;
    req.length          = length;
    req.priority        = priority;
    req.callback        = std::move(cb);

    const bool has_override = overrides_.contains(req.normalized_path);
    const uint64_t seek     = has_override ? timing_.override_seek_cost : timing_.seek_cycles;
    req.remaining_cycles    = seek + static_cast<uint64_t>(length) * timing_.cycles_per_byte;
    req.state               = DvdRequestState::Pending;

    queue_.push_back(std::move(req));
    return queue_.back().request_id;
}

uint64_t VjDvdFstVfs::enqueue_read_path(
    std::string_view virtual_path,
    uint32_t offset,
    uint32_t length,
    int32_t priority,
    DvdReadCallback cb
) {
    const std::string norm = normalize_path(virtual_path);
    const int32_t entrynum = path_to_entrynum(norm);

    QueuedRequest req{};
    req.request_id      = next_request_id_++;
    req.entrynum        = entrynum;
    req.normalized_path = norm;
    req.offset          = offset;
    req.length          = length;
    req.priority        = priority;
    req.callback        = std::move(cb);

    const bool has_override = overrides_.contains(norm);
    const uint64_t seek     = has_override ? timing_.override_seek_cost : timing_.seek_cycles;
    req.remaining_cycles    = seek + static_cast<uint64_t>(length) * timing_.cycles_per_byte;
    req.state               = DvdRequestState::Pending;

    queue_.push_back(std::move(req));
    return queue_.back().request_id;
}

bool VjDvdFstVfs::cancel_request(uint64_t request_id) {
    for (auto it = queue_.begin(); it != queue_.end(); ++it) {
        if (it->request_id == request_id) {
            DvdReadResult res{};
            res.request_id = request_id;
            res.entrynum   = it->entrynum;
            res.state      = DvdRequestState::Canceled;
            auto cb        = std::move(it->callback);
            queue_.erase(it);
            ++stats_.canceled_reads;
            if (cb) {
                cb(res);
            }
            return true;
        }
    }
    return false;
}

uint32_t VjDvdFstVfs::tick_cycles(uint64_t cycle_budget) {
    uint32_t completed_now = 0u;
    uint64_t remaining     = cycle_budget;

    while (remaining > 0u && !queue_.empty()) {
        // Pick highest priority (lowest numeric value; FIFO tie-breaker by request_id)
        auto best = std::min_element(queue_.begin(), queue_.end(), [](const QueuedRequest& a, const QueuedRequest& b) {
            if (a.priority != b.priority) {
                return a.priority < b.priority;
            }
            return a.request_id < b.request_id;
        });

        best->state = DvdRequestState::InProgress;
        if (remaining < best->remaining_cycles) {
            best->remaining_cycles -= remaining;
            remaining = 0u;
            break;
        }

        remaining -= best->remaining_cycles;
        best->remaining_cycles = 0u;

        QueuedRequest finished = std::move(*best);
        queue_.erase(best);

        DvdReadResult res = execute_read_now(
            finished.request_id,
            finished.entrynum,
            finished.normalized_path,
            finished.offset,
            finished.length
        );
        if (finished.callback) {
            finished.callback(res);
        }
        ++completed_now;
    }

    return completed_now;
}

} // namespace vj::runtime
