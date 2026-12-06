#include "vj_decomp_dispatch_registry.hpp"

#include <charconv>
#include <cctype>
#include <fstream>
#include <sstream>

namespace vj::decompiled {

namespace {

bool parse_u32_token(std::string_view token, uint32_t& out_value) noexcept {
    while (!token.empty() && std::isspace(static_cast<unsigned char>(token.front())) != 0) {
        token.remove_prefix(1u);
    }
    while (!token.empty() && std::isspace(static_cast<unsigned char>(token.back())) != 0) {
        token.remove_suffix(1u);
    }
    if (token.empty()) {
        return false;
    }

    int base = 10;
    if (token.size() > 2u && token[0] == '0' && (token[1] == 'x' || token[1] == 'X')) {
        token.remove_prefix(2u);
        base = 16;
    }
    if (token.empty()) {
        return false;
    }

    uint32_t parsed = 0u;
    const char* begin = token.data();
    const char* end = token.data() + token.size();
    const auto res = std::from_chars(begin, end, parsed, base);
    if (res.ec != std::errc{} || res.ptr != end) {
        return false;
    }
    out_value = parsed;
    return true;
}

bool extract_json_string_field(std::string_view obj, std::string_view key, std::string& out_val) {
    const std::string needle = "\"" + std::string(key) + "\"";
    const size_t key_pos = obj.find(needle);
    if (key_pos == std::string_view::npos) {
        return false;
    }
    const size_t colon = obj.find(':', key_pos + needle.size());
    if (colon == std::string_view::npos) {
        return false;
    }
    size_t pos = colon + 1u;
    while (pos < obj.size() && std::isspace(static_cast<unsigned char>(obj[pos])) != 0) {
        ++pos;
    }
    if (pos >= obj.size() || obj[pos] != '"') {
        return false;
    }
    ++pos;
    const size_t close_quote = obj.find('"', pos);
    if (close_quote == std::string_view::npos) {
        return false;
    }
    out_val = std::string(obj.substr(pos, close_quote - pos));
    return true;
}

bool extract_json_u32_field(std::string_view obj, std::string_view key, uint32_t& out_val) {
    std::string as_str;
    if (extract_json_string_field(obj, key, as_str)) {
        return parse_u32_token(as_str, out_val);
    }

    const std::string needle = "\"" + std::string(key) + "\"";
    const size_t key_pos = obj.find(needle);
    if (key_pos == std::string_view::npos) {
        return false;
    }
    const size_t colon = obj.find(':', key_pos + needle.size());
    if (colon == std::string_view::npos) {
        return false;
    }
    size_t pos = colon + 1u;
    while (pos < obj.size() && std::isspace(static_cast<unsigned char>(obj[pos])) != 0) {
        ++pos;
    }
    size_t end_pos = pos;
    while (end_pos < obj.size() &&
           (std::isalnum(static_cast<unsigned char>(obj[end_pos])) != 0 || obj[end_pos] == 'x' || obj[end_pos] == 'X')) {
        ++end_pos;
    }
    if (end_pos == pos) {
        return false;
    }
    return parse_u32_token(obj.substr(pos, end_pos - pos), out_val);
}

} // namespace

std::string_view dispatch_status_to_string(DispatchRegisterStatus status) noexcept {
    switch (status) {
        case DispatchRegisterStatus::Ok:                   return "OK";
        case DispatchRegisterStatus::NullHandler:          return "NULL_HANDLER";
        case DispatchRegisterStatus::UnalignedAddress:     return "UNALIGNED_ADDRESS";
        case DispatchRegisterStatus::OutOfTextSection:     return "OUT_OF_TEXT_SECTION";
        case DispatchRegisterStatus::NonEntryHookRejected: return "NON_ENTRY_HOOK_REJECTED";
        case DispatchRegisterStatus::DuplicateEntry:       return "DUPLICATE_ENTRY";
    }
    return "NON_ENTRY_HOOK_REJECTED";
}

DecompDispatchRegistry::DecompDispatchRegistry(uint32_t text_start, uint32_t text_end) noexcept
    : text_start_(text_start), text_end_(text_end) {}

void DecompDispatchRegistry::configure_text_bounds(uint32_t text_start, uint32_t text_end) noexcept {
    text_start_ = text_start;
    text_end_ = text_end;
}

void DecompDispatchRegistry::clear() noexcept {
    known_entries_.clear();
    handlers_.clear();
    rejected_null_handler_ = 0u;
    rejected_unaligned_ = 0u;
    rejected_out_of_text_ = 0u;
    rejected_non_entry_ = 0u;
    rejected_duplicate_ = 0u;
}

bool DecompDispatchRegistry::is_in_text_section(uint32_t ppc_va) const noexcept {
    return text_end_ > text_start_ && ppc_va >= text_start_ && ppc_va < text_end_;
}

bool DecompDispatchRegistry::is_known_entry_point(uint32_t ppc_va) const noexcept {
    return known_entries_.find(ppc_va) != known_entries_.end();
}

bool DecompDispatchRegistry::register_known_entry_point(uint32_t ppc_va, std::string_view symbol_name) {
    if ((ppc_va & 3u) != 0u) {
        return false;
    }
    if (!is_in_text_section(ppc_va)) {
        return false;
    }
    known_entries_[ppc_va] = std::string(symbol_name);
    return true;
}

size_t DecompDispatchRegistry::load_symbol_manifest_json(std::string_view json_text) {
    size_t loaded = 0u;
    size_t pos = 0u;
    while (pos < json_text.size()) {
        const size_t obj_start = json_text.find('{', pos);
        if (obj_start == std::string_view::npos) {
            break;
        }
        const size_t obj_end = json_text.find('}', obj_start + 1u);
        if (obj_end == std::string_view::npos) {
            break;
        }
        const std::string_view obj = json_text.substr(obj_start, obj_end - obj_start + 1u);

        uint32_t va = 0u;
        const bool has_va =
            extract_json_u32_field(obj, "addr", va) ||
            extract_json_u32_field(obj, "va", va) ||
            extract_json_u32_field(obj, "address", va) ||
            extract_json_u32_field(obj, "entry", va);

        if (has_va) {
            std::string sym_name;
            if (!extract_json_string_field(obj, "name", sym_name) &&
                !extract_json_string_field(obj, "symbol", sym_name)) {
                sym_name = "fn_verified";
            }
            if (register_known_entry_point(va, sym_name)) {
                ++loaded;
            }
        }
        pos = obj_end + 1u;
    }
    return loaded;
}

bool DecompDispatchRegistry::load_symbol_manifest_file(
    const std::filesystem::path& manifest_path,
    size_t& out_loaded_count) {
    out_loaded_count = 0u;
    std::string content;
    {
        std::ifstream ifs(manifest_path, std::ios::in | std::ios::binary);
        if (!ifs.is_open()) {
            return false;
        }
        std::ostringstream oss;
        oss << ifs.rdbuf();
        content = oss.str();
    }
    out_loaded_count = load_symbol_manifest_json(content);
    return out_loaded_count > 0u;
}

DispatchRegisterStatus DecompDispatchRegistry::register_handler(
    uint32_t ppc_va,
    std::string_view handler_label,
    LiftedDispatchFn handler,
    bool allow_override) {
    if (handler == nullptr) {
        ++rejected_null_handler_;
        return DispatchRegisterStatus::NullHandler;
    }
    if ((ppc_va & 3u) != 0u) {
        ++rejected_unaligned_;
        return DispatchRegisterStatus::UnalignedAddress;
    }
    if (!is_in_text_section(ppc_va)) {
        ++rejected_out_of_text_;
        return DispatchRegisterStatus::OutOfTextSection;
    }
    const auto known_it = known_entries_.find(ppc_va);
    if (known_it == known_entries_.end()) {
        ++rejected_non_entry_;
        return DispatchRegisterStatus::NonEntryHookRejected;
    }
    if (!allow_override && handlers_.find(ppc_va) != handlers_.end()) {
        ++rejected_duplicate_;
        return DispatchRegisterStatus::DuplicateEntry;
    }

    RegisteredDispatchEntry entry{};
    entry.ppc_va = ppc_va;
    entry.symbol_name = known_it->second;
    entry.handler_label = std::string(handler_label);
    entry.handler = handler;
    entry.call_count = 0u;
    handlers_[ppc_va] = std::move(entry);
    return DispatchRegisterStatus::Ok;
}

const RegisteredDispatchEntry* DecompDispatchRegistry::lookup(uint32_t ppc_va) const noexcept {
    const auto it = handlers_.find(ppc_va);
    if (it == handlers_.end()) {
        return nullptr;
    }
    return &it->second;
}

bool DecompDispatchRegistry::dispatch(
    uint32_t ppc_va,
    void* user_ctx,
    uint32_t arg0,
    uint32_t arg1,
    int32_t& out_return_code) noexcept {
    const auto it = handlers_.find(ppc_va);
    if (it == handlers_.end() || it->second.handler == nullptr) {
        return false;
    }
    ++it->second.call_count;
    out_return_code = it->second.handler(user_ctx, arg0, arg1);
    return true;
}

DispatchAuditReport DecompDispatchRegistry::audit_report() const noexcept {
    DispatchAuditReport report{};
    report.text_start = text_start_;
    report.text_end = text_end_;
    report.known_entry_point_count = known_entries_.size();
    report.registered_handler_count = handlers_.size();
    report.rejected_null_handler = rejected_null_handler_;
    report.rejected_unaligned = rejected_unaligned_;
    report.rejected_out_of_text = rejected_out_of_text_;
    report.rejected_non_entry = rejected_non_entry_;
    report.rejected_duplicate = rejected_duplicate_;
    return report;
}

} // namespace vj::decompiled
