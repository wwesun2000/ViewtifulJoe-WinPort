#include "vj_mod_loader.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <fstream>
#include <system_error>

namespace vj::runtime {

bool VjModLoader::is_safe_relative_path(std::string_view rel_path) noexcept {
    if (rel_path.empty()) {
        return false;
    }
    if (rel_path.front() == '/' || rel_path.front() == '\\') {
        return false;
    }
    for (char c : rel_path) {
        if (c == '\0' || c == ':') {
            return false;
        }
    }

    size_t start = 0u;
    while (start <= rel_path.size()) {
        size_t end = start;
        while (end < rel_path.size() && rel_path[end] != '/' && rel_path[end] != '\\') {
            ++end;
        }
        const std::string_view seg = rel_path.substr(start, end - start);
        if (seg == "..") {
            return false;
        }
        if (end >= rel_path.size()) {
            break;
        }
        start = end + 1u;
    }
    return true;
}

bool VjModLoader::is_known_vj_game_id(std::string_view game_id) noexcept {
    return game_id == "GVFJ08" || game_id == "GVFE08" || game_id == "GVFP08" ||
           game_id == "GVJJ08" || game_id == "GVJE08" || game_id == "GVJP08";
}

bool VjModLoader::supports_game_id(const ModManifest& m, std::string_view active_game_id) noexcept {
    if (m.supported_game_ids.empty()) {
        return true;
    }
    for (const std::string& gid : m.supported_game_ids) {
        if (gid == "*" || gid == active_game_id) {
            return true;
        }
    }
    return false;
}

bool VjModLoader::read_file_bytes_closed(const std::filesystem::path& path, std::vector<uint8_t>& out_bytes) {
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) {
        return false;
    }
    in.seekg(0, std::ios::end);
    const std::streamoff sz = in.tellg();
    in.seekg(0, std::ios::beg);
    if (sz < 0) {
        in.close();
        return false;
    }
    out_bytes.resize(static_cast<size_t>(sz));
    if (sz > 0) {
        in.read(reinterpret_cast<char*>(out_bytes.data()), sz);
    }
    const bool ok = !in.bad();
    in.close();
    return ok;
}

bool VjModLoader::extract_raw_field(std::string_view json, std::string_view key, std::string& out_raw) {
    const std::string quoted_key = "\"" + std::string(key) + "\"";
    size_t search_pos = 0u;
    while (search_pos < json.size()) {
        const size_t kpos = json.find(quoted_key, search_pos);
        if (kpos == std::string_view::npos) {
            return false;
        }
        size_t pos = kpos + quoted_key.size();
        while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos])) != 0) {
            ++pos;
        }
        if (pos >= json.size() || json[pos] != ':') {
            search_pos = kpos + quoted_key.size();
            continue;
        }
        ++pos;
        while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos])) != 0) {
            ++pos;
        }
        if (pos >= json.size()) {
            return false;
        }

        const char first = json[pos];
        if (first == '"') {
            size_t end = pos + 1u;
            while (end < json.size()) {
                if (json[end] == '\\' && end + 1u < json.size()) {
                    end += 2u;
                    continue;
                }
                if (json[end] == '"') {
                    out_raw = std::string(json.substr(pos, end - pos + 1u));
                    return true;
                }
                ++end;
            }
            return false;
        }
        if (first == '{' || first == '[') {
            const char open_ch = first;
            const char close_ch = (first == '{') ? '}' : ']';
            int depth = 0;
            bool in_str = false;
            size_t end = pos;
            while (end < json.size()) {
                const char c = json[end];
                if (in_str) {
                    if (c == '\\' && end + 1u < json.size()) {
                        end += 2u;
                        continue;
                    }
                    if (c == '"') {
                        in_str = false;
                    }
                } else {
                    if (c == '"') {
                        in_str = true;
                    } else if (c == open_ch) {
                        ++depth;
                    } else if (c == close_ch) {
                        --depth;
                        if (depth == 0) {
                            out_raw = std::string(json.substr(pos, end - pos + 1u));
                            return true;
                        }
                    }
                }
                ++end;
            }
            return false;
        }

        size_t end = pos;
        while (end < json.size() && json[end] != ',' && json[end] != '}' && json[end] != ']' &&
               std::isspace(static_cast<unsigned char>(json[end])) == 0) {
            ++end;
        }
        out_raw = std::string(json.substr(pos, end - pos));
        return !out_raw.empty();
    }
    return false;
}

bool VjModLoader::extract_string_field(std::string_view json, std::string_view key, std::string& out_str) {
    std::string raw;
    if (!extract_raw_field(json, key, raw) || raw.size() < 2u || raw.front() != '"' || raw.back() != '"') {
        return false;
    }
    std::string decoded;
    decoded.reserve(raw.size() - 2u);
    for (size_t i = 1u; i + 1u < raw.size(); ++i) {
        if (raw[i] == '\\' && i + 2u < raw.size()) {
            const char esc = raw[i + 1u];
            switch (esc) {
                case '\\': decoded.push_back('\\'); break;
                case '"':  decoded.push_back('"');  break;
                case 'n':  decoded.push_back('\n'); break;
                case 'r':  decoded.push_back('\r'); break;
                case 't':  decoded.push_back('\t'); break;
                default:   decoded.push_back(esc);  break;
            }
            ++i;
            continue;
        }
        decoded.push_back(raw[i]);
    }
    out_str = std::move(decoded);
    return true;
}

bool VjModLoader::extract_i32_field(std::string_view json, std::string_view key, int32_t& out_val) {
    std::string raw;
    if (!extract_raw_field(json, key, raw) || raw.empty()) {
        return false;
    }
    int32_t val = 0;
    const auto [ptr, ec] = std::from_chars(raw.data(), raw.data() + raw.size(), val, 10);
    if (ec != std::errc{} || ptr != raw.data() + raw.size()) {
        return false;
    }
    out_val = val;
    return true;
}

bool VjModLoader::extract_u32_field(std::string_view json, std::string_view key, uint32_t& out_val) {
    std::string raw;
    if (!extract_raw_field(json, key, raw) || raw.empty()) {
        return false;
    }
    std::string_view sv = raw;
    if (sv.size() >= 2u && sv.front() == '"' && sv.back() == '"') {
        sv = sv.substr(1u, sv.size() - 2u);
    }
    int base = 10;
    if (sv.size() > 2u && sv[0] == '0' && (sv[1] == 'x' || sv[1] == 'X')) {
        sv = sv.substr(2u);
        base = 16;
    }
    uint32_t val = 0u;
    const auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), val, base);
    if (ec != std::errc{} || ptr != sv.data() + sv.size()) {
        return false;
    }
    out_val = val;
    return true;
}

bool VjModLoader::extract_bool_field(std::string_view json, std::string_view key, bool& out_val) {
    std::string raw;
    if (!extract_raw_field(json, key, raw)) {
        return false;
    }
    if (raw == "true") {
        out_val = true;
        return true;
    }
    if (raw == "false") {
        out_val = false;
        return true;
    }
    return false;
}

std::vector<std::string> VjModLoader::extract_string_array(std::string_view json, std::string_view key) {
    std::vector<std::string> items;
    std::string raw;
    if (!extract_raw_field(json, key, raw) || raw.size() < 2u || raw.front() != '[' || raw.back() != ']') {
        return items;
    }
    size_t i = 1u;
    while (i + 1u < raw.size()) {
        if (raw[i] == '"') {
            size_t end = i + 1u;
            std::string val;
            while (end < raw.size() && raw[end] != '"') {
                if (raw[end] == '\\' && end + 1u < raw.size()) {
                    ++end;
                }
                val.push_back(raw[end]);
                ++end;
            }
            items.push_back(std::move(val));
            i = end + 1u;
        } else {
            ++i;
        }
    }
    return items;
}

std::vector<std::string> VjModLoader::extract_object_array(std::string_view json, std::string_view key) {
    std::vector<std::string> objs;
    std::string raw;
    if (!extract_raw_field(json, key, raw) || raw.size() < 2u || raw.front() != '[' || raw.back() != ']') {
        return objs;
    }
    size_t i = 1u;
    while (i + 1u < raw.size()) {
        if (raw[i] == '{') {
            int depth = 0;
            bool in_str = false;
            size_t end = i;
            while (end < raw.size()) {
                const char c = raw[end];
                if (in_str) {
                    if (c == '\\' && end + 1u < raw.size()) {
                        end += 2u;
                        continue;
                    }
                    if (c == '"') {
                        in_str = false;
                    }
                } else {
                    if (c == '"') {
                        in_str = true;
                    } else if (c == '{') {
                        ++depth;
                    } else if (c == '}') {
                        --depth;
                        if (depth == 0) {
                            objs.push_back(raw.substr(i, end - i + 1u));
                            i = end + 1u;
                            break;
                        }
                    }
                }
                ++end;
            }
            if (depth != 0) {
                break;
            }
        } else {
            ++i;
        }
    }
    return objs;
}

bool VjModLoader::parse_manifest_json(
    std::string_view json_text,
    const std::filesystem::path& mod_dir,
    ModManifest& out_manifest,
    std::string& out_err
) {
    ModManifest m{};
    m.mod_root_dir = mod_dir;

    if (!extract_string_field(json_text, "id", m.id) || m.id.empty()) {
        out_err = "mod.json missing required 'id' field.";
        return false;
    }
    if (!extract_string_field(json_text, "name", m.name) || m.name.empty()) {
        m.name = m.id;
    }
    (void)extract_string_field(json_text, "version", m.version);
    (void)extract_string_field(json_text, "author", m.author);
    (void)extract_i32_field(json_text, "priority", m.priority);
    (void)extract_bool_field(json_text, "enabled", m.enabled);

    m.supported_game_ids = extract_string_array(json_text, "game_ids");
    if (m.supported_game_ids.empty()) {
        m.supported_game_ids = extract_string_array(json_text, "supported_game_ids");
    }
    if (m.supported_game_ids.empty()) {
        std::string single_gid;
        if (extract_string_field(json_text, "game_id", single_gid) && !single_gid.empty()) {
            m.supported_game_ids.push_back(std::move(single_gid));
        }
    }

    if (extract_string_field(json_text, "assets_subdir", m.assets_subdir) && !m.assets_subdir.empty()) {
        if (!is_safe_relative_path(m.assets_subdir)) {
            out_err = "Rejected unsafe path traversal in assets_subdir.";
            return false;
        }
    }

    auto parse_override_array = [&](std::string_view arr_key,
                                    std::string_view vpath_key,
                                    std::string_view file_key) -> bool {
        for (const std::string& obj : extract_object_array(json_text, arr_key)) {
            ModAssetOverrideDesc desc{};
            if ((!extract_string_field(obj, vpath_key, desc.virtual_fst_path) &&
                 !extract_string_field(obj, "virtual_path", desc.virtual_fst_path) &&
                 !extract_string_field(obj, "virtual_fst_path", desc.virtual_fst_path)) ||
                (!extract_string_field(obj, file_key, desc.relative_file_path) &&
                 !extract_string_field(obj, "file", desc.relative_file_path) &&
                 !extract_string_field(obj, "relative_file_path", desc.relative_file_path))) {
                out_err = "Invalid entry in " + std::string(arr_key) + ".";
                return false;
            }
            if (!is_safe_relative_path(desc.relative_file_path)) {
                out_err = "Rejected unsafe path traversal in " + std::string(arr_key) + ".file.";
                return false;
            }
            (void)extract_bool_field(obj, "decompress_lzs", desc.decompress_lzs);
            m.explicit_overrides.push_back(std::move(desc));
        }
        return true;
    };

    if (!parse_override_array("fst_overrides", "virtual_path", "file")) {
        return false;
    }
    if (!parse_override_array("explicit_overrides", "virtual_fst_path", "relative_file_path")) {
        return false;
    }

    for (const std::string& obj : extract_object_array(json_text, "rel_patches")) {
        ModRelPatchDesc rp{};
        if (!extract_string_field(obj, "file", rp.relative_rel_path)) {
            out_err = "Invalid entry in rel_patches.";
            return false;
        }
        if (!is_safe_relative_path(rp.relative_rel_path)) {
            out_err = "Rejected unsafe path traversal in rel_patches.file.";
            return false;
        }
        (void)extract_u32_field(obj, "module_id", rp.expected_module_id);
        (void)extract_u32_field(obj, "load_vaddr", rp.load_vaddr);
        m.rel_patches.push_back(std::move(rp));
    }

    out_manifest = std::move(m);
    out_err.clear();
    return true;
}

ModScanReport VjModLoader::scan_mods_directory(
    const std::filesystem::path& mods_root,
    std::string_view active_game_id
) {
    manifests_.clear();
    ModScanReport rep{};

    std::error_code ec;
    if (!std::filesystem::exists(mods_root, ec) || !std::filesystem::is_directory(mods_root, ec)) {
        return rep;
    }

    for (const auto& entry : std::filesystem::directory_iterator(mods_root, ec)) {
        if (!entry.is_directory(ec)) {
            continue;
        }
        const std::filesystem::path manifest_path = entry.path() / "mod.json";
        if (!std::filesystem::exists(manifest_path, ec)) {
            continue;
        }
        ++rep.mods_discovered;

        std::vector<uint8_t> raw_bytes;
        if (!read_file_bytes_closed(manifest_path, raw_bytes)) {
            ++rep.mods_rejected_invalid;
            rep.warnings.push_back("Failed to read " + manifest_path.string());
            continue;
        }
        const std::string json_text(reinterpret_cast<const char*>(raw_bytes.data()), raw_bytes.size());

        ModManifest manifest{};
        std::string parse_err;
        if (!parse_manifest_json(json_text, entry.path(), manifest, parse_err)) {
            ++rep.mods_rejected_invalid;
            rep.warnings.push_back(manifest_path.string() + ": " + parse_err);
            continue;
        }
        if (!manifest.enabled) {
            ++rep.mods_skipped_disabled;
            continue;
        }
        if (!supports_game_id(manifest, active_game_id)) {
            ++rep.mods_skipped_region;
            continue;
        }

        manifests_.push_back(std::move(manifest));
        ++rep.mods_accepted;
    }

    std::sort(
        manifests_.begin(),
        manifests_.end(),
        [](const ModManifest& a, const ModManifest& b) {
            if (a.priority != b.priority) {
                return a.priority < b.priority;
            }
            return a.id < b.id;
        }
    );

    return rep;
}

ModApplyReport VjModLoader::apply_to_vfs(
    VjDvdFstVfs& vfs,
    RelMemoryRegion* rel_mem,
    uint32_t rel_base_vaddr
) {
    ModApplyReport rep{};
    uint32_t rel_cursor = rel_base_vaddr;

    for (const ModManifest& m : manifests_) {
        bool mod_had_error = false;

        if (!m.assets_subdir.empty()) {
            const std::filesystem::path overlay_dir = m.mod_root_dir / m.assets_subdir;
            std::error_code ec;
            if (std::filesystem::exists(overlay_dir, ec) && std::filesystem::is_directory(overlay_dir, ec)) {
                std::string mnt_err;
                if (vfs.mount_mod_overlay(overlay_dir, m.priority, mnt_err)) {
                    ++rep.overlay_dirs_mounted;
                } else {
                    mod_had_error = true;
                    rep.errors.push_back(m.id + ": " + mnt_err);
                }
            }
        }

        for (const ModAssetOverrideDesc& ov : m.explicit_overrides) {
            const std::filesystem::path host_file = m.mod_root_dir / ov.relative_file_path;
            std::vector<uint8_t> payload;
            if (!read_file_bytes_closed(host_file, payload)) {
                mod_had_error = true;
                rep.errors.push_back(m.id + ": missing override file " + ov.relative_file_path);
                continue;
            }
            if (ov.decompress_lzs) {
                const CodecFormat fmt = detect_codec_format(payload);
                CodecResult dec{};
                if (fmt == CodecFormat::Yaz0) {
                    dec = decode_yaz0(payload);
                } else if (fmt == CodecFormat::Lzss0x10) {
                    dec = decode_lzss10(payload);
                } else {
                    dec = decode_packbits_rle(payload);
                }
                if (!dec.ok) {
                    mod_had_error = true;
                    rep.errors.push_back(m.id + ": LZS/RLE decode failed for " + ov.relative_file_path);
                    continue;
                }
                payload = std::move(dec.data);
                ++rep.lzs_assets_decoded;
            }
            if (vfs.add_memory_override(ov.virtual_fst_path, std::move(payload), m.priority)) {
                ++rep.explicit_overrides_added;
            }
        }

        if (rel_mem != nullptr) {
            for (const ModRelPatchDesc& rp : m.rel_patches) {
                const std::filesystem::path rel_file = m.mod_root_dir / rp.relative_rel_path;
                std::vector<uint8_t> rel_bytes;
                if (!read_file_bytes_closed(rel_file, rel_bytes)) {
                    mod_had_error = true;
                    rep.errors.push_back(m.id + ": missing rel patch " + rp.relative_rel_path);
                    continue;
                }
                const RelParseResult parsed = RelModuleLoader::parse_rel(rel_bytes);
                if (!parsed.ok) {
                    mod_had_error = true;
                    rep.errors.push_back(m.id + ": REL parse failed: " + parsed.error);
                    continue;
                }
                if (rp.expected_module_id != 0u && parsed.module.header.id != rp.expected_module_id) {
                    mod_had_error = true;
                    rep.errors.push_back(m.id + ": REL module_id mismatch");
                    continue;
                }
                const uint32_t target_vaddr = (rp.load_vaddr != 0u) ? rp.load_vaddr : rel_cursor;
                const RelLoadResult loaded = RelModuleLoader::load_into_memory(parsed.module, *rel_mem, target_vaddr);
                if (!loaded.ok) {
                    mod_had_error = true;
                    rep.errors.push_back(m.id + ": REL load failed: " + loaded.error);
                    continue;
                }
                const RelRelocStats reloc = RelModuleLoader::apply_relocations(parsed.module, loaded.loaded_sections, *rel_mem);
                if (!reloc.ok) {
                    mod_had_error = true;
                    rep.errors.push_back(m.id + ": REL reloc failed: " + reloc.error);
                    continue;
                }
                rel_cursor = (target_vaddr + loaded.total_allocated_bytes + 31u) & ~31u;
                ++rep.rel_patches_loaded;
            }
        }

        if (!mod_had_error) {
            ++rep.mods_applied;
        }
    }

    rep.ok = rep.errors.empty();
    return rep;
}

} // namespace vj::runtime
