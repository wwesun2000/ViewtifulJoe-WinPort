#pragma once

#include <cctype>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

namespace ngc {

std::filesystem::path current_executable_directory();

// Returns true when path uses Wine/Proton Z-drive mapping (e.g. "Z:/..." or "z:/...").
inline bool is_proton_z_drive_path(const std::string& p) noexcept {
    if (p.size() < 3u) return false;
    const unsigned char drive = static_cast<unsigned char>(p[0]);
    const bool is_z = (drive == 'Z' || drive == 'z');
    const bool is_sep = (p[2] == '/' || p[2] == '\\');
    return is_z && p[1] == ':' && is_sep;
}

// Normalizes separators to '/', collapses redundant internal slashes, and resolves lexical '.' / '..'.
inline std::string normalize_config_json_path(const std::string& p) {
    if (p.empty()) return {};

    // Trim leading/trailing ASCII whitespace
    size_t start = 0u;
    while (start < p.size() && std::isspace(static_cast<unsigned char>(p[start])) != 0) {
        ++start;
    }
    size_t end = p.size();
    while (end > start && std::isspace(static_cast<unsigned char>(p[end - 1u])) != 0) {
        --end;
    }
    if (start >= end) return {};

    std::string raw = p.substr(start, end - start);
    for (char& ch : raw) {
        if (ch == '\\') ch = '/';
    }

    // Preserve UNC prefix "//" if present, collapse duplicate slashes elsewhere
    const bool is_unc = (raw.size() >= 2u && raw[0] == '/' && raw[1] == '/');
    std::string collapsed;
    collapsed.reserve(raw.size());
    for (size_t i = 0u; i < raw.size(); ++i) {
        if (raw[i] == '/' && !collapsed.empty() && collapsed.back() == '/') {
            if (is_unc && collapsed.size() == 1u) {
                collapsed.push_back('/');
            }
            continue;
        }
        collapsed.push_back(raw[i]);
    }

    // Preserve Windows drive prefix (e.g. "Z:/...") while normalizing lexical segments
    const bool has_drive = (collapsed.size() >= 3u &&
                            std::isalpha(static_cast<unsigned char>(collapsed[0])) != 0 &&
                            collapsed[1] == ':' &&
                            collapsed[2] == '/');
    std::string prefix;
    std::string body = collapsed;
    if (has_drive) {
        prefix = collapsed.substr(0u, 3u);
        body = collapsed.substr(3u);
    } else if (is_unc) {
        prefix = "//";
        body = collapsed.substr(2u);
    } else if (!collapsed.empty() && collapsed[0] == '/') {
        prefix = "/";
        body = collapsed.substr(1u);
    }

    std::vector<std::string> parts;
    size_t pos = 0u;
    while (pos <= body.size()) {
        const size_t slash = body.find('/', pos);
        const std::string seg = (slash == std::string::npos)
            ? body.substr(pos)
            : body.substr(pos, slash - pos);
        if (!seg.empty() && seg != ".") {
            if (seg == "..") {
                if (!parts.empty() && parts.back() != "..") {
                    parts.pop_back();
                } else if (prefix.empty()) {
                    parts.push_back(seg);
                }
            } else {
                parts.push_back(seg);
            }
        }
        if (slash == std::string::npos) break;
        pos = slash + 1u;
    }

    std::string out = prefix;
    for (size_t i = 0u; i < parts.size(); ++i) {
        if (i > 0u) out.push_back('/');
        out += parts[i];
    }
    if (out.empty() && !collapsed.empty()) {
        return ".";
    }
    return out;
}

// Converts a Proton/Wine Z-drive path ("Z:/home/...") into its POSIX root path ("/home/...").
// Non-Z paths are returned normalized without altering their root.
inline std::string strip_proton_z_prefix(const std::string& p) {
    const std::string norm = normalize_config_json_path(p);
    if (is_proton_z_drive_path(norm)) {
        return norm.substr(2u); // keeps leading '/'
    }
    return norm;
}

// Normalizes a path for the active platform, automatically mapping Proton Z:/ paths to POSIX on non-Win32.
inline std::string normalize_runtime_path(const std::string& p) {
#ifdef _WIN32
    return normalize_config_json_path(p);
#else
    return strip_proton_z_prefix(p);
#endif
}

// Clean template contract: default shipped config must keep iso_path empty (no local drive path).
inline bool is_clean_template_iso_path(const std::string& iso_path) noexcept {
    for (char ch : iso_path) {
        if (std::isspace(static_cast<unsigned char>(ch)) == 0) {
            return false;
        }
    }
    return true;
}

// Ensures parent directory exists before saving settings JSON (crucial on direct EXE launch & Linux/Proton).
inline bool ensure_config_parent_dir(const std::string& path) {
    namespace fs = std::filesystem;
    const std::string norm = normalize_runtime_path(path);
    if (norm.empty()) return false;
    std::error_code ec;
    fs::path p(norm);
    if (p.has_parent_path() && !p.parent_path().empty()) {
        fs::create_directories(p.parent_path(), ec);
        return !ec;
    }
    return true;
}

// Resolves config/<name>.json relative to CWD first, then <exe_dir> and parent repo roots.
inline std::string resolve_config_path(const std::string& explicit_or_default_path,
                                       const std::string& default_rel = "config/game_settings.json") {
    namespace fs = std::filesystem;
    std::error_code ec;
    const std::string norm_default = normalize_config_json_path(default_rel);
    const std::string norm_explicit = normalize_runtime_path(explicit_or_default_path);
    const fs::path def_p(norm_default);

    if (!norm_explicit.empty() && norm_explicit != norm_default) {
#ifdef _WIN32
        // On Windows/Proton, if a Proton Z:/ path does not exist, keep normalized form cleanly.
        if (is_proton_z_drive_path(norm_explicit) && !fs::exists(fs::path(norm_explicit), ec)) {
            const std::string stripped = strip_proton_z_prefix(norm_explicit);
            if (fs::exists(fs::path(stripped), ec)) {
                return stripped;
            }
        }
#endif
        return norm_explicit;
    }

    std::vector<fs::path> candidates;
    const fs::path cwd = fs::current_path(ec);
    if (!ec && !cwd.empty()) {
        candidates.push_back(cwd / def_p);
    }

    const fs::path exe_dir = current_executable_directory();
    if (!exe_dir.empty()) {
        candidates.push_back(exe_dir / def_p);
        if (exe_dir.has_parent_path()) {
            candidates.push_back(exe_dir.parent_path() / def_p);
            if (exe_dir.parent_path().has_parent_path()) {
                candidates.push_back(exe_dir.parent_path().parent_path() / def_p);
            }
        }
    }

    for (const auto& cand : candidates) {
        if (!cand.empty() && fs::exists(cand, ec)) {
            return normalize_runtime_path(cand.string());
        }
    }

    if (!exe_dir.empty()) {
        const fs::path parent_cfg_dir = exe_dir.parent_path() / def_p.parent_path();
        if (exe_dir.has_parent_path() &&
            (fs::is_directory(parent_cfg_dir, ec) || fs::exists(exe_dir.parent_path() / "README.md", ec))) {
            return normalize_runtime_path((exe_dir.parent_path() / def_p).string());
        }
        return normalize_runtime_path((exe_dir / def_p).string());
    }
    return norm_default;
}

} // namespace ngc
