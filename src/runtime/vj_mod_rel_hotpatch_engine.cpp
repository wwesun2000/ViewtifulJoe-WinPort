#include "runtime/vj_mod_rel_hotpatch_engine.hpp"

#include <bit>
#include <cctype>
#include <cstdlib>
#include <cstring>

namespace vj::runtime {

namespace {

[[nodiscard]] bool extract_json_string_field(
    std::string_view obj,
    std::string_view key,
    std::string& out_val
) {
    const std::string pat = "\"" + std::string(key) + "\"";
    const size_t kpos = obj.find(pat);
    if (kpos == std::string_view::npos) return false;
    const size_t colon = obj.find(':', kpos + pat.size());
    if (colon == std::string_view::npos) return false;
    const size_t q1 = obj.find('"', colon + 1u);
    if (q1 == std::string_view::npos) return false;
    const size_t q2 = obj.find('"', q1 + 1u);
    if (q2 == std::string_view::npos) return false;
    out_val.assign(obj.substr(q1 + 1u, q2 - q1 - 1u));
    return true;
}

[[nodiscard]] bool extract_json_token_field(
    std::string_view obj,
    std::string_view key,
    std::string& out_tok
) {
    const std::string pat = "\"" + std::string(key) + "\"";
    const size_t kpos = obj.find(pat);
    if (kpos == std::string_view::npos) return false;
    const size_t colon = obj.find(':', kpos + pat.size());
    if (colon == std::string_view::npos) return false;
    size_t p = colon + 1u;
    while (p < obj.size() && std::isspace(static_cast<unsigned char>(obj[p]))) ++p;
    if (p >= obj.size()) return false;
    if (obj[p] == '"') {
        const size_t q2 = obj.find('"', p + 1u);
        if (q2 == std::string_view::npos) return false;
        out_tok.assign(obj.substr(p + 1u, q2 - p - 1u));
        return true;
    }
    size_t e = p;
    while (e < obj.size() && obj[e] != ',' && obj[e] != '}' && !std::isspace(static_cast<unsigned char>(obj[e]))) {
        ++e;
    }
    out_tok.assign(obj.substr(p, e - p));
    return !out_tok.empty();
}

[[nodiscard]] bool parse_u32_auto(const std::string& s, uint32_t& out) noexcept {
    if (s.empty()) return false;
    char* end = nullptr;
    const unsigned long v = std::strtoul(s.c_str(), &end, 0);
    if (end == s.c_str() || *end != '\0') return false;
    out = static_cast<uint32_t>(v);
    return true;
}

[[nodiscard]] bool parse_f32_auto(const std::string& s, float& out) noexcept {
    if (s.empty()) return false;
    char* end = nullptr;
    const float v = std::strtof(s.c_str(), &end);
    if (end == s.c_str() || *end != '\0') return false;
    out = v;
    return true;
}

} // namespace

void VjModRelHotpatchEngine::reset() {
    active_game_id_.clear();
    regions_.clear();
    applied_.clear();
}

void VjModRelHotpatchEngine::add_allowed_region(uint32_t base_addr, uint32_t byte_size, std::string label) {
    regions_.push_back(ModPatchAllowedRegion{base_addr, byte_size, std::move(label)});
}

bool VjModRelHotpatchEngine::is_range_allowed(uint32_t addr, size_t len) const noexcept {
    if (len == 0u) return false;
    const uint64_t end = static_cast<uint64_t>(addr) + len;
    for (const auto& r : regions_) {
        const uint64_t rend = static_cast<uint64_t>(r.base_addr) + r.byte_size;
        if (addr >= r.base_addr && end <= rend) {
            return true;
        }
    }
    return false;
}

size_t VjModRelHotpatchEngine::value_byte_size(ModPatchValueType t) noexcept {
    switch (t) {
        case ModPatchValueType::U8:    return 1u;
        case ModPatchValueType::U16Be: return 2u;
        case ModPatchValueType::U32Be: return 4u;
        case ModPatchValueType::F32Be: return 4u;
    }
    return 4u;
}

void VjModRelHotpatchEngine::encode_value_be(const ModPatchWriteOp& op, uint8_t out_bytes[4]) noexcept {
    switch (op.type) {
        case ModPatchValueType::U8:
            out_bytes[0] = static_cast<uint8_t>(op.u32_val & 0xFFu);
            break;
        case ModPatchValueType::U16Be:
            out_bytes[0] = static_cast<uint8_t>((op.u32_val >> 8u) & 0xFFu);
            out_bytes[1] = static_cast<uint8_t>(op.u32_val & 0xFFu);
            break;
        case ModPatchValueType::U32Be:
            out_bytes[0] = static_cast<uint8_t>((op.u32_val >> 24u) & 0xFFu);
            out_bytes[1] = static_cast<uint8_t>((op.u32_val >> 16u) & 0xFFu);
            out_bytes[2] = static_cast<uint8_t>((op.u32_val >> 8u) & 0xFFu);
            out_bytes[3] = static_cast<uint8_t>(op.u32_val & 0xFFu);
            break;
        case ModPatchValueType::F32Be: {
            const uint32_t bits = std::bit_cast<uint32_t>(op.f32_val);
            out_bytes[0] = static_cast<uint8_t>((bits >> 24u) & 0xFFu);
            out_bytes[1] = static_cast<uint8_t>((bits >> 16u) & 0xFFu);
            out_bytes[2] = static_cast<uint8_t>((bits >> 8u) & 0xFFu);
            out_bytes[3] = static_cast<uint8_t>(bits & 0xFFu);
            break;
        }
    }
}

bool VjModRelHotpatchEngine::parse_patch_json(std::string_view json_text, ModPatchBundle& out_bundle) {
    ModPatchBundle b{};
    if (!extract_json_string_field(json_text, "patch_id", b.patch_id) ||
        !extract_json_string_field(json_text, "game_id", b.game_id)) {
        return false;
    }

    const size_t wpos = json_text.find("\"writes\"");
    if (wpos == std::string_view::npos) return false;
    const size_t arr_open = json_text.find('[', wpos);
    const size_t arr_close = json_text.find(']', arr_open == std::string_view::npos ? 0u : arr_open);
    if (arr_open == std::string_view::npos || arr_close == std::string_view::npos) return false;

    size_t pos = arr_open + 1u;
    while (pos < arr_close) {
        const size_t o1 = json_text.find('{', pos);
        if (o1 == std::string_view::npos || o1 >= arr_close) break;
        const size_t o2 = json_text.find('}', o1 + 1u);
        if (o2 == std::string_view::npos || o2 > arr_close) return false;
        const std::string_view obj = json_text.substr(o1, o2 - o1 + 1u);

        std::string addr_s, type_s, val_s, exp_s;
        if (!extract_json_token_field(obj, "addr", addr_s) ||
            !extract_json_string_field(obj, "type", type_s) ||
            !extract_json_token_field(obj, "value", val_s)) {
            return false;
        }

        ModPatchWriteOp op{};
        if (!parse_u32_auto(addr_s, op.addr)) return false;

        if (type_s == "u8") {
            op.type = ModPatchValueType::U8;
            if (!parse_u32_auto(val_s, op.u32_val)) return false;
        } else if (type_s == "u16") {
            op.type = ModPatchValueType::U16Be;
            if (!parse_u32_auto(val_s, op.u32_val)) return false;
        } else if (type_s == "u32") {
            op.type = ModPatchValueType::U32Be;
            if (!parse_u32_auto(val_s, op.u32_val)) return false;
        } else if (type_s == "f32") {
            op.type = ModPatchValueType::F32Be;
            if (!parse_f32_auto(val_s, op.f32_val)) return false;
        } else {
            return false;
        }

        if (extract_json_token_field(obj, "expected", exp_s)) {
            uint32_t ev = 0u;
            if (!parse_u32_auto(exp_s, ev)) return false;
            op.expected_u32 = ev;
        }

        b.writes.push_back(op);
        pos = o2 + 1u;
    }

    out_bundle = std::move(b);
    return true;
}

bool VjModRelHotpatchEngine::is_patch_applied(const std::string& patch_id) const noexcept {
    for (const auto& rec : applied_) {
        if (rec.patch_id == patch_id) return true;
    }
    return false;
}

ModPatchApplyResult VjModRelHotpatchEngine::apply_patch(
    const ModPatchBundle& bundle,
    const ModPatchReadMemFn& read_mem,
    const ModPatchWriteMemFn& write_mem
) {
    ModPatchApplyResult res{};
    if (bundle.game_id != "*" && !active_game_id_.empty() && bundle.game_id != active_game_id_) {
        res.status = ModPatchStatus::GameIdSkipped;
        return res;
    }
    if (is_patch_applied(bundle.patch_id)) {
        res.status = ModPatchStatus::DuplicatePatchId;
        return res;
    }
    if (!read_mem || !write_mem) {
        res.status = ModPatchStatus::MemoryIoFailed;
        return res;
    }

    ModPatchAppliedRecord rec{};
    rec.patch_id = bundle.patch_id;

    auto rollback_partial = [&]() {
        for (size_t k = rec.backups.size(); k > 0u; --k) {
            const auto& bk = rec.backups[k - 1u];
            (void)write_mem(bk.addr, bk.original_bytes.data(), bk.original_bytes.size());
        }
        res.writes_applied = 0u;
        res.rolled_back_on_error = !rec.backups.empty();
    };

    for (const auto& op : bundle.writes) {
        const size_t len = value_byte_size(op.type);
        if (!is_range_allowed(op.addr, len)) {
            rollback_partial();
            res.status = ModPatchStatus::OutOfBoundsRegion;
            return res;
        }

        std::vector<uint8_t> orig(len, uint8_t{0u});
        if (!read_mem(op.addr, orig.data(), len)) {
            rollback_partial();
            res.status = ModPatchStatus::MemoryIoFailed;
            return res;
        }

        if (op.expected_u32.has_value()) {
            ModPatchWriteOp exp_op{};
            exp_op.type = op.type;
            exp_op.u32_val = *op.expected_u32;
            uint8_t exp_bytes[4]{};
            encode_value_be(exp_op, exp_bytes);
            if (std::memcmp(orig.data(), exp_bytes, len) != 0) {
                rollback_partial();
                res.status = ModPatchStatus::ExpectedBytesMismatch;
                return res;
            }
        }

        uint8_t new_bytes[4]{};
        encode_value_be(op, new_bytes);
        if (!write_mem(op.addr, new_bytes, len)) {
            rollback_partial();
            res.status = ModPatchStatus::MemoryIoFailed;
            return res;
        }

        rec.backups.push_back(ModPatchBackupSlice{op.addr, std::move(orig)});
        res.writes_applied += 1u;
    }

    applied_.push_back(std::move(rec));
    res.status = ModPatchStatus::Ok;
    return res;
}

bool VjModRelHotpatchEngine::rollback_patch(
    const std::string& patch_id,
    const ModPatchWriteMemFn& write_mem
) {
    if (!write_mem) return false;
    for (size_t i = applied_.size(); i > 0u; --i) {
        if (applied_[i - 1u].patch_id == patch_id) {
            const auto& rec = applied_[i - 1u];
            for (size_t k = rec.backups.size(); k > 0u; --k) {
                const auto& bk = rec.backups[k - 1u];
                (void)write_mem(bk.addr, bk.original_bytes.data(), bk.original_bytes.size());
            }
            applied_.erase(applied_.begin() + static_cast<std::ptrdiff_t>(i - 1u));
            return true;
        }
    }
    return false;
}

size_t VjModRelHotpatchEngine::rollback_all(const ModPatchWriteMemFn& write_mem) {
    if (!write_mem) return 0u;
    const size_t count = applied_.size();
    while (!applied_.empty()) {
        const auto& rec = applied_.back();
        for (size_t k = rec.backups.size(); k > 0u; --k) {
            const auto& bk = rec.backups[k - 1u];
            (void)write_mem(bk.addr, bk.original_bytes.data(), bk.original_bytes.size());
        }
        applied_.pop_back();
    }
    return count;
}

} // namespace vj::runtime
