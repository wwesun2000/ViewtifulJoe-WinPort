#include "runtime/vj_crash_minidump_sanitizer.hpp"

#include <cctype>
#include <cstdio>

namespace vj::runtime {

namespace {

[[nodiscard]] bool is_ascii_alpha(char c) noexcept {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

[[nodiscard]] bool is_path_sep(char c) noexcept {
    return c == '\\' || c == '/';
}

[[nodiscard]] bool is_path_delim(char c) noexcept {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' ||
           c == '"' || c == '\'' || c == ',' || c == ';' ||
           c == ')' || c == ']' || c == '}' || c == '>' || c == '<';
}

[[nodiscard]] bool iequals_at(std::string_view s, size_t pos, std::string_view lit) noexcept {
    if (pos + lit.size() > s.size()) {
        return false;
    }
    for (size_t i = 0u; i < lit.size(); ++i) {
        const unsigned char a = static_cast<unsigned char>(s[pos + i]);
        const unsigned char b = static_cast<unsigned char>(lit[i]);
        if (std::tolower(a) != std::tolower(b)) {
            return false;
        }
    }
    return true;
}

uint32_t replace_all_case_insensitive(
    std::string& text,
    std::string_view needle,
    std::string_view replacement
) {
    if (needle.empty()) {
        return 0u;
    }
    uint32_t count = 0u;
    size_t pos = 0u;
    while (pos + needle.size() <= text.size()) {
        if (iequals_at(text, pos, needle)) {
            text.replace(pos, needle.size(), replacement);
            pos += replacement.size();
            ++count;
        } else {
            ++pos;
        }
    }
    return count;
}

} // namespace

bool VjCrashMinidumpSanitizer::has_unredacted_drive_path(std::string_view text) noexcept {
    for (size_t i = 0u; i + 2u < text.size(); ++i) {
        if (is_ascii_alpha(text[i]) && text[i + 1u] == ':' && is_path_sep(text[i + 2u])) {
            if (i == 0u || !std::isalnum(static_cast<unsigned char>(text[i - 1u]))) {
                return true;
            }
        }
    }
    return false;
}

CrashSanTextResult VjCrashMinidumpSanitizer::sanitize_text(
    std::string_view input,
    const CrashSanOptions& opts
) {
    CrashSanTextResult res{};
    std::string out;
    out.reserve(input.size());

    size_t i = 0u;
    while (i < input.size()) {
        // 1. Windows drive path: [A-Za-z]:[\|/]...
        if (i + 2u < input.size() &&
            is_ascii_alpha(input[i]) &&
            input[i + 1u] == ':' &&
            is_path_sep(input[i + 2u]) &&
            (i == 0u || !std::isalnum(static_cast<unsigned char>(input[i - 1u])))) {

            // Check for Users\<name>
            const size_t after_root = i + 3u;
            if (iequals_at(input, after_root, "Users") &&
                after_root + 5u < input.size() &&
                is_path_sep(input[after_root + 5u])) {
                size_t name_end = after_root + 6u;
                while (name_end < input.size() && !is_path_sep(input[name_end]) && !is_path_delim(input[name_end])) {
                    ++name_end;
                }
                out += "<USER_HOME>";
                res.user_home_redactions += 1u;
                i = name_end;
                continue;
            }

            out += "<DRIVE_ROOT>/";
            res.drive_root_redactions += 1u;
            i = after_root;
            continue;
        }

        // 2. Unix / macOS user home path: /home/<name> or /Users/<name>
        if (input[i] == '/' && (i == 0u || is_path_delim(input[i - 1u]) || input[i - 1u] == '=')) {
            size_t prefix_len = 0u;
            if (iequals_at(input, i, "/home/")) {
                prefix_len = 6u;
            } else if (iequals_at(input, i, "/Users/")) {
                prefix_len = 7u;
            }
            if (prefix_len > 0u) {
                size_t name_end = i + prefix_len;
                while (name_end < input.size() && !is_path_sep(input[name_end]) && !is_path_delim(input[name_end])) {
                    ++name_end;
                }
                if (name_end > i + prefix_len) {
                    out += "<USER_HOME>";
                    res.user_home_redactions += 1u;
                    i = name_end;
                    continue;
                }
            }
        }

        // 3. Optional backslash normalization inside paths
        if (opts.normalize_backslashes && input[i] == '\\') {
            out.push_back('/');
        } else {
            out.push_back(input[i]);
        }
        ++i;
    }

    // 4. Redact explicit username & machine name tokens
    if (!opts.local_username.empty()) {
        res.username_redactions += replace_all_case_insensitive(out, opts.local_username, "<USER>");
    }
    if (!opts.host_machine_name.empty()) {
        res.username_redactions += replace_all_case_insensitive(out, opts.host_machine_name, "<HOST>");
    }

    // 5. Simple email redaction
    if (opts.redact_emails) {
        size_t at = out.find('@');
        while (at != std::string::npos) {
            size_t start = at;
            while (start > 0u) {
                const char c = out[start - 1u];
                if (std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '_' || c == '-' || c == '+') {
                    --start;
                } else {
                    break;
                }
            }
            size_t end = at + 1u;
            bool has_dot = false;
            while (end < out.size()) {
                const char c = out[end];
                if (std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '-') {
                    if (c == '.') has_dot = true;
                    ++end;
                } else {
                    break;
                }
            }
            if (start < at && end > at + 1u && has_dot) {
                out.replace(start, end - start, "<REDACTED_EMAIL>");
                res.email_redactions += 1u;
                at = out.find('@', start + 16u);
            } else {
                at = out.find('@', at + 1u);
            }
        }
    }

    res.total_redactions = res.user_home_redactions + res.drive_root_redactions +
                           res.username_redactions + res.email_redactions;
    res.sanitized = std::move(out);
    return res;
}

std::string VjCrashMinidumpSanitizer::escape_json_string(std::string_view text) {
    std::string out;
    out.reserve(text.size() + 8u);
    for (char c : text) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20u) {
                    char hex[8]{};
                    std::snprintf(hex, sizeof(hex), "\\u%04x", static_cast<unsigned>(static_cast<unsigned char>(c)));
                    out += hex;
                } else {
                    out.push_back(c);
                }
                break;
        }
    }
    return out;
}

std::string VjCrashMinidumpSanitizer::format_issue_bundle_json(
    const CrashSanIssueBundle& bundle,
    const CrashSanOptions& opts,
    CrashSanTextResult* out_log_stats
) {
    const auto san_log = sanitize_text(bundle.raw_diagnostic_log, opts);
    const auto san_gsys = sanitize_text(bundle.gsys_state, opts);
    if (out_log_stats != nullptr) {
        *out_log_stats = san_log;
    }

    char reg_buf[128]{};
    std::snprintf(
        reg_buf,
        sizeof(reg_buf),
        "\"ppc_pc\":\"0x%08X\",\"ppc_lr\":\"0x%08X\",\"ppc_sp\":\"0x%08X\"",
        bundle.ppc_pc,
        bundle.ppc_lr,
        bundle.ppc_sp
    );

    std::string json;
    json.reserve(san_log.sanitized.size() + 256u);
    json += "{";
    json += "\"build_sha\":\"" + escape_json_string(bundle.build_sha) + "\",";
    json += "\"game_id\":\"" + escape_json_string(bundle.game_id) + "\",";
    json += reg_buf;
    json += ",\"gsys_state\":\"" + escape_json_string(san_gsys.sanitized) + "\",";
    json += "\"redaction_count\":" + std::to_string(san_log.total_redactions + san_gsys.total_redactions) + ",";
    json += "\"sanitized_log\":\"" + escape_json_string(san_log.sanitized) + "\"";
    json += "}";
    return json;
}

} // namespace vj::runtime
