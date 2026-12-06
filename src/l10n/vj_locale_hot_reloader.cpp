#include "vj_locale_hot_reloader.hpp"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <sstream>

namespace vj::l10n {

namespace {

void skip_ws(std::string_view s, std::size_t& pos) noexcept {
    while (pos < s.size() &&
           (s[pos] == ' ' || s[pos] == '\t' || s[pos] == '\r' || s[pos] == '\n')) {
        ++pos;
    }
}

bool parse_json_string(std::string_view s, std::size_t& pos, std::string& out) {
    skip_ws(s, pos);
    if (pos >= s.size() || s[pos] != '"') {
        return false;
    }
    ++pos;
    out.clear();
    while (pos < s.size()) {
        const char c = s[pos++];
        if (c == '"') {
            return true;
        }
        if (c == '\\' && pos < s.size()) {
            const char esc = s[pos++];
            switch (esc) {
            case '"':  out.push_back('"'); break;
            case '\\': out.push_back('\\'); break;
            case '/':  out.push_back('/'); break;
            case 'n':  out.push_back('\n'); break;
            case 'r':  out.push_back('\r'); break;
            case 't':  out.push_back('\t'); break;
            default:   out.push_back(esc); break;
            }
        } else {
            out.push_back(c);
        }
    }
    return false;
}

void skip_json_value(std::string_view s, std::size_t& pos) {
    skip_ws(s, pos);
    if (pos >= s.size()) {
        return;
    }
    if (s[pos] == '"') {
        std::string dummy;
        (void)parse_json_string(s, pos, dummy);
        return;
    }
    if (s[pos] == '{' || s[pos] == '[') {
        const char open  = s[pos];
        const char close = (open == '{') ? '}' : ']';
        int depth = 0;
        bool in_str = false;
        while (pos < s.size()) {
            const char c = s[pos++];
            if (in_str) {
                if (c == '\\' && pos < s.size()) {
                    ++pos;
                } else if (c == '"') {
                    in_str = false;
                }
                continue;
            }
            if (c == '"') {
                in_str = true;
            } else if (c == open) {
                ++depth;
            } else if (c == close) {
                --depth;
                if (depth <= 0) {
                    return;
                }
            }
        }
        return;
    }
    while (pos < s.size() && s[pos] != ',' && s[pos] != '}' && s[pos] != ']') {
        ++pos;
    }
}

bool parse_object_kv(std::string_view s,
                     std::size_t& pos,
                     std::string_view target_locale_code,
                     std::unordered_map<std::string, std::string>& out_entries) {
    skip_ws(s, pos);
    if (pos >= s.size() || s[pos] != '{') {
        return false;
    }
    ++pos;
    while (pos < s.size()) {
        skip_ws(s, pos);
        if (pos < s.size() && s[pos] == '}') {
            ++pos;
            return true;
        }
        std::string key;
        if (!parse_json_string(s, pos, key)) {
            return false;
        }
        skip_ws(s, pos);
        if (pos >= s.size() || s[pos] != ':') {
            return false;
        }
        ++pos;
        skip_ws(s, pos);
        if (pos >= s.size()) {
            return false;
        }

        if (s[pos] == '"') {
            std::string val;
            if (!parse_json_string(s, pos, val)) {
                return false;
            }
            out_entries[key] = std::move(val);
        } else if (s[pos] == '{') {
            if (key == "entries") {
                if (!parse_object_kv(s, pos, target_locale_code, out_entries)) {
                    return false;
                }
            } else {
                // Nested entry object: look for "text" or target_locale_code ("zh_CN", "en_US", "ja_JP")
                std::unordered_map<std::string, std::string> nested;
                if (!parse_object_kv(s, pos, target_locale_code, nested)) {
                    return false;
                }
                const auto it_loc = nested.find(std::string(target_locale_code));
                if (it_loc != nested.end()) {
                    out_entries[key] = it_loc->second;
                } else {
                    const auto it_txt = nested.find("text");
                    if (it_txt != nested.end()) {
                        out_entries[key] = it_txt->second;
                    }
                }
            }
        } else {
            skip_json_value(s, pos);
        }

        skip_ws(s, pos);
        if (pos < s.size() && s[pos] == ',') {
            ++pos;
        }
    }
    return false;
}

} // namespace

VjLocaleHotReloader::VjLocaleHotReloader() {
    set_primary_locale(HotReloadLocale::ZhCn);
}

std::string_view VjLocaleHotReloader::locale_code(HotReloadLocale loc) noexcept {
    switch (loc) {
    case HotReloadLocale::ZhCn: return "zh_CN";
    case HotReloadLocale::EnUs: return "en_US";
    case HotReloadLocale::JaJp: return "ja_JP";
    }
    return "en_US";
}

std::vector<HotReloadLocale> VjLocaleHotReloader::build_fallback_chain(HotReloadLocale primary) {
    std::vector<HotReloadLocale> chain;
    chain.reserve(3u);
    chain.push_back(primary);
    constexpr HotReloadLocale kDefaultOrder[3] = {
        HotReloadLocale::ZhCn,
        HotReloadLocale::EnUs,
        HotReloadLocale::JaJp
    };
    for (HotReloadLocale loc : kDefaultOrder) {
        if (loc != primary) {
            chain.push_back(loc);
        }
    }
    return chain;
}

void VjLocaleHotReloader::set_primary_locale(HotReloadLocale primary) {
    primary_locale_ = primary;
    fallback_chain_ = build_fallback_chain(primary);
}

uint64_t VjLocaleHotReloader::fnv1a_64(std::string_view data) noexcept {
    uint64_t h = 14695981039346656037ull;
    for (unsigned char c : data) {
        h ^= static_cast<uint64_t>(c);
        h *= 1099511628211ull;
    }
    return h;
}

std::string VjLocaleHotReloader::escape_json_string(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 8u);
    for (char c : s) {
        switch (c) {
        case '"':  out.append("\\\""); break;
        case '\\': out.append("\\\\"); break;
        case '\n': out.append("\\n"); break;
        case '\r': out.append("\\r"); break;
        case '\t': out.append("\\t"); break;
        default:   out.push_back(c); break;
        }
    }
    return out;
}

bool VjLocaleHotReloader::parse_simple_json_map(std::string_view content,
                                                HotReloadLocale target_locale,
                                                std::unordered_map<std::string, std::string>& out_entries) {
    // Skip UTF-8 BOM if present
    std::size_t pos = 0u;
    if (content.size() >= 3u &&
        static_cast<uint8_t>(content[0]) == 0xEFu &&
        static_cast<uint8_t>(content[1]) == 0xBBu &&
        static_cast<uint8_t>(content[2]) == 0xBFu) {
        pos = 3u;
    }
    out_entries.clear();
    return parse_object_kv(content, pos, locale_code(target_locale), out_entries);
}

bool VjLocaleHotReloader::load_layer_from_disk(HotReloadLayerInfo& layer, bool force_read) {
    std::error_code ec;
    if (!std::filesystem::exists(layer.file_path, ec) || ec) {
        return false;
    }
    const auto ftime = std::filesystem::last_write_time(layer.file_path, ec);
    if (ec) {
        return false;
    }
    const auto fsize = std::filesystem::file_size(layer.file_path, ec);
    if (ec) {
        return false;
    }
    const int64_t mtime_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
                                 ftime.time_since_epoch())
                                 .count();

    std::string content;
    {
        std::ifstream ifs(layer.file_path, std::ios::binary);
        if (!ifs.is_open()) {
            return false;
        }
        std::ostringstream oss;
        oss << ifs.rdbuf();
        content = oss.str();
        ifs.close();
    }

    const uint64_t h = fnv1a_64(content);
    if (!force_read && mtime_ns == layer.last_mtime_ns &&
        fsize == layer.last_size && h == layer.content_hash) {
        return false;
    }

    std::unordered_map<std::string, std::string> parsed;
    if (!parse_simple_json_map(content, layer.locale, parsed)) {
        return false;
    }

    layer.entries       = std::move(parsed);
    layer.last_mtime_ns = mtime_ns;
    layer.last_size     = static_cast<uint64_t>(fsize);
    layer.content_hash  = h;
    ++layer.reload_count;
    return true;
}

void VjLocaleHotReloader::sort_layers_by_priority() {
    std::stable_sort(layers_.begin(), layers_.end(), [](const HotReloadLayerInfo& a, const HotReloadLayerInfo& b) {
        return a.priority > b.priority;
    });
}

bool VjLocaleHotReloader::register_base_file(HotReloadLocale locale, const std::filesystem::path& path) {
    HotReloadLayerInfo info{};
    info.label     = std::string("base:") + std::string(locale_code(locale));
    info.file_path = path;
    info.locale    = locale;
    info.priority  = 0;
    info.is_patch  = false;
    if (!load_layer_from_disk(info, true)) {
        return false;
    }
    layers_.push_back(std::move(info));
    sort_layers_by_priority();
    return true;
}

bool VjLocaleHotReloader::register_patch_file(std::string label,
                                              HotReloadLocale locale,
                                              const std::filesystem::path& path,
                                              int32_t priority) {
    HotReloadLayerInfo info{};
    info.label     = std::move(label);
    info.file_path = path;
    info.locale    = locale;
    info.priority  = (priority <= 0) ? 1 : priority;
    info.is_patch  = true;
    if (!load_layer_from_disk(info, true)) {
        return false;
    }
    layers_.push_back(std::move(info));
    sort_layers_by_priority();
    return true;
}

uint32_t VjLocaleHotReloader::poll_and_reload_changed() {
    uint32_t reloaded = 0u;
    for (auto& layer : layers_) {
        if (load_layer_from_disk(layer, false)) {
            ++reloaded;
            ++total_reloads_;
        }
    }
    return reloaded;
}

HotReloadLookupResult VjLocaleHotReloader::resolve(std::string_view key, std::string_view raw_fallback) {
    HotReloadLookupResult res{};
    res.key = std::string(key);

    for (std::size_t idx = 0u; idx < fallback_chain_.size(); ++idx) {
        const HotReloadLocale loc = fallback_chain_[idx];
        // Layers are sorted descending by priority -> highest priority patch checked first
        for (const auto& layer : layers_) {
            if (layer.locale != loc) {
                continue;
            }
            const auto it = layer.entries.find(res.key);
            if (it != layer.entries.end()) {
                res.text            = it->second;
                res.resolved_locale = loc;
                res.source_tier     = layer.is_patch ? HotReloadSourceTier::FanPatch
                                                     : HotReloadSourceTier::BaseLocale;
                res.found           = true;
                res.used_fallback   = (idx > 0u);
                res.source_label    = layer.label;
                return res;
            }
        }
    }

    // Deduplicated missing-key discovery log
    auto& rec = missing_keys_[res.key];
    if (rec.hit_count == 0ull) {
        rec.key          = res.key;
        rec.raw_fallback = std::string(raw_fallback.empty() ? key : raw_fallback);
    }
    ++rec.hit_count;

    res.text            = rec.raw_fallback;
    res.resolved_locale = primary_locale_;
    res.source_tier     = HotReloadSourceTier::RawFallback;
    res.found           = false;
    res.used_fallback   = true;
    res.source_label    = "raw";
    return res;
}

std::vector<HotReloadMissingKeyRecord> VjLocaleHotReloader::missing_keys_snapshot() const {
    std::vector<HotReloadMissingKeyRecord> out;
    out.reserve(missing_keys_.size());
    for (const auto& kv : missing_keys_) {
        out.push_back(kv.second);
    }
    std::sort(out.begin(), out.end(), [](const HotReloadMissingKeyRecord& a, const HotReloadMissingKeyRecord& b) {
        return a.key < b.key;
    });
    return out;
}

std::string VjLocaleHotReloader::export_missing_keys_json() const {
    const auto list = missing_keys_snapshot();
    std::string out = "{\"missing_count\":";
    out.append(std::to_string(list.size()));
    out.append(",\"keys\":[");
    for (std::size_t i = 0u; i < list.size(); ++i) {
        if (i > 0u) {
            out.push_back(',');
        }
        out.append("{\"key\":\"");
        out.append(escape_json_string(list[i].key));
        out.append("\",\"raw_fallback\":\"");
        out.append(escape_json_string(list[i].raw_fallback));
        out.append("\",\"hit_count\":");
        out.append(std::to_string(list[i].hit_count));
        out.push_back('}');
    }
    out.append("]}");
    return out;
}

bool VjLocaleHotReloader::write_missing_keys_json(const std::filesystem::path& out_path) const {
    std::ofstream ofs(out_path, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) {
        return false;
    }
    const std::string json = export_missing_keys_json();
    ofs.write(json.data(), static_cast<std::streamsize>(json.size()));
    ofs.close();
    return static_cast<bool>(ofs);
}

void VjLocaleHotReloader::clear_missing_keys() noexcept {
    missing_keys_.clear();
}

} // namespace vj::l10n
