#include "vj_iso_fst_mod_vfs.hpp"

#include <utility>

namespace vj::runtime {

VjIsoFstModVfs::VjIsoFstModVfs(const IsoFstModVfsConfig& cfg) : cfg_(cfg) {
    vfs_.set_timing_model(cfg_.dvd_timing);
}

void VjIsoFstModVfs::reset() {
    vfs_.reset();
    vfs_.set_timing_model(cfg_.dvd_timing);
    mod_loader_.clear();
    total_lookups_   = 0ull;
    rejected_unsafe_ = 0ull;
    override_reads_  = 0ull;
    fallback_reads_  = 0ull;
    failed_reads_    = 0ull;
}

bool VjIsoFstModVfs::attach_iso_reader(const IsoStreamReader& iso_reader, std::string& err_msg) {
    if (!iso_reader.is_open()) {
        err_msg = "iso_reader_not_open";
        return false;
    }

    const std::vector<uint8_t>& raw_fst = iso_reader.raw_fst();
    if (!raw_fst.empty()) {
        if (!vfs_.parse_fst(raw_fst, err_msg)) {
            return false;
        }
    }

    const IsoStreamReader* reader_ptr = &iso_reader;
    vfs_.set_base_disc_reader(
        [reader_ptr](uint32_t disc_offset, uint32_t length, std::vector<uint8_t>& out_bytes) -> bool {
            out_bytes = reader_ptr->read_slice(disc_offset, length);
            return out_bytes.size() == static_cast<size_t>(length);
        }
    );
    err_msg.clear();
    return true;
}

IsoFstModMountReport VjIsoFstModVfs::mount_mods(
    const std::filesystem::path& mods_root,
    std::string_view active_game_id
) {
    IsoFstModMountReport rep{};
    cfg_.mods_root      = mods_root;
    cfg_.active_game_id = std::string(active_game_id);

    std::error_code ec{};
    if (mods_root.empty() || !std::filesystem::exists(mods_root, ec) || ec) {
        rep.ok    = false;
        rep.error = "mods_root_not_found";
        return rep;
    }

    rep.scan_report  = mod_loader_.scan_mods_directory(mods_root, active_game_id);
    rep.apply_report = mod_loader_.apply_to_vfs(vfs_, nullptr, 0u);
    rep.ok           = rep.apply_report.ok;
    if (!rep.ok && !rep.apply_report.errors.empty()) {
        rep.error = rep.apply_report.errors.front();
    }
    return rep;
}

bool VjIsoFstModVfs::add_safe_memory_override(
    std::string_view virtual_path,
    std::vector<uint8_t> payload,
    int32_t priority
) {
    std::string norm{};
    if (!validate_and_normalize_vpath(virtual_path, norm)) {
        return false;
    }
    return vfs_.add_memory_override(norm, std::move(payload), priority);
}

bool VjIsoFstModVfs::validate_and_normalize_vpath(
    std::string_view raw_path,
    std::string& out_normalized
) {
    out_normalized.clear();
    if (raw_path.empty()) {
        return false;
    }

    // Reject absolute paths, drive letters, NUL bytes, and parent-dir traversal.
    for (const char ch : raw_path) {
        if (ch == '\0' || ch == ':') {
            return false;
        }
    }
    if (raw_path.front() == '/' || raw_path.front() == '\\') {
        return false;
    }
    if (!VjModLoader::is_safe_relative_path(raw_path)) {
        return false;
    }

    const std::string norm = VjDvdFstVfs::normalize_path(raw_path);
    std::string_view rel = norm;
    while (!rel.empty() && rel.front() == '/') {
        rel.remove_prefix(1u);
    }
    if (rel.empty() || !VjModLoader::is_safe_relative_path(rel)) {
        return false;
    }

    out_normalized = std::string(rel);
    return true;
}

IsoFstModLookupResult VjIsoFstModVfs::resolve(std::string_view virtual_path) {
    ++total_lookups_;
    IsoFstModLookupResult out{};

    std::string norm{};
    if (!validate_and_normalize_vpath(virtual_path, norm)) {
        ++rejected_unsafe_;
        out.rejected_unsafe = true;
        out.error           = "unsafe_virtual_path_rejected";
        return out;
    }

    const VfsResolvedEntry resolved = vfs_.resolve_path(norm);
    if (!resolved.found) {
        out.error = "path_not_found";
        return out;
    }

    out.found          = true;
    out.from_override  = resolved.is_overridden;
    out.entrynum       = resolved.entrynum;
    out.priority       = resolved.override_priority;
    out.size_bytes     = resolved.size_bytes;
    out.canonical_path = resolved.canonical_path;
    return out;
}

DvdReadResult VjIsoFstModVfs::read_file(
    std::string_view virtual_path,
    uint32_t offset,
    uint32_t length
) {
    DvdReadResult res{};

    std::string norm{};
    if (!validate_and_normalize_vpath(virtual_path, norm)) {
        ++rejected_unsafe_;
        ++failed_reads_;
        res.state = DvdRequestState::Error;
        res.error = "unsafe_virtual_path_rejected";
        return res;
    }

    const VfsResolvedEntry resolved = vfs_.resolve_path(norm);
    if (!resolved.found || resolved.is_dir) {
        ++failed_reads_;
        res.state = DvdRequestState::Error;
        res.error = "path_not_found";
        return res;
    }

    uint32_t effective_len = length;
    if (effective_len == 0u) {
        if (offset >= resolved.size_bytes) {
            res.state         = DvdRequestState::Completed;
            res.entrynum      = resolved.entrynum;
            res.from_override = resolved.is_overridden;
            return res;
        }
        effective_len = resolved.size_bytes - offset;
    }

    res = vfs_.sync_read_path(norm, offset, effective_len);
    if (res.state == DvdRequestState::Completed) {
        if (res.from_override) {
            ++override_reads_;
        } else {
            ++fallback_reads_;
        }
    } else {
        ++failed_reads_;
    }
    return res;
}

IsoFstModVfsStats VjIsoFstModVfs::stats() const noexcept {
    IsoFstModVfsStats s{};
    s.total_lookups    = total_lookups_;
    s.rejected_unsafe  = rejected_unsafe_;
    s.override_reads   = override_reads_;
    s.fallback_reads   = fallback_reads_;
    s.failed_reads     = failed_reads_;
    s.loaded_mod_count = mod_loader_.loaded_manifests().size();
    s.vfs              = vfs_.stats();
    return s;
}

} // namespace vj::runtime
