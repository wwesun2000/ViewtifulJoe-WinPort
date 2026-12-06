#include "vj_v11_hotspot_profiler.hpp"

#include <algorithm>
#include <iomanip>
#include <sstream>
#include <unordered_map>

namespace vj {
namespace {

[[nodiscard]] bool parse_hex_u32(std::string_view s, uint32_t& out) noexcept {
    if (s.size() >= 2u && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        s.remove_prefix(2u);
    }
    if (s.empty() || s.size() > 8u) {
        return false;
    }
    uint32_t acc = 0u;
    for (const char ch : s) {
        uint32_t d = 0u;
        if (ch >= '0' && ch <= '9') {
            d = static_cast<uint32_t>(ch - '0');
        } else if (ch >= 'a' && ch <= 'f') {
            d = static_cast<uint32_t>(ch - 'a' + 10);
        } else if (ch >= 'A' && ch <= 'F') {
            d = static_cast<uint32_t>(ch - 'A' + 10);
        } else {
            return false;
        }
        acc = (acc << 4u) | d;
    }
    out = acc;
    return true;
}

[[nodiscard]] bool extract_str(std::string_view obj, std::string_view key, std::string_view& val) noexcept {
    const std::string needle = "\"" + std::string(key) + "\"";
    const size_t k = obj.find(needle);
    if (k == std::string_view::npos) {
        return false;
    }
    const size_t col = obj.find(':', k + needle.size());
    if (col == std::string_view::npos) {
        return false;
    }
    const size_t q1 = obj.find('"', col + 1u);
    if (q1 == std::string_view::npos) {
        return false;
    }
    const size_t q2 = obj.find('"', q1 + 1u);
    if (q2 == std::string_view::npos) {
        return false;
    }
    val = obj.substr(q1 + 1u, q2 - q1 - 1u);
    return true;
}

[[nodiscard]] std::string json_escape(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (const char c : s) {
        if (c == '"' || c == '\\') {
            out.push_back('\\');
        }
        out.push_back(c);
    }
    return out;
}

} // namespace

void VjV11HotspotProfiler::set_symbols(std::vector<VjV11SymbolEntry> symbols) {
    symbols_ = std::move(symbols);
    std::sort(symbols_.begin(), symbols_.end(), [](const VjV11SymbolEntry& a, const VjV11SymbolEntry& b) {
        return a.entry_va < b.entry_va;
    });
}

size_t VjV11HotspotProfiler::load_symbols_from_json(std::string_view json_text) {
    std::vector<VjV11SymbolEntry> parsed;
    size_t pos = 0u;
    while (pos < json_text.size()) {
        const size_t lb = json_text.find('{', pos);
        if (lb == std::string_view::npos) {
            break;
        }
        const size_t rb = json_text.find('}', lb + 1u);
        if (rb == std::string_view::npos) {
            break;
        }
        const std::string_view obj = json_text.substr(lb, rb - lb + 1u);
        std::string_view s_va{}, e_va{}, name{};
        if (extract_str(obj, "entry_va", s_va) && extract_str(obj, "end_va", e_va) && extract_str(obj, "name", name)) {
            uint32_t entry_v = 0u, end_v = 0u;
            if (parse_hex_u32(s_va, entry_v) && parse_hex_u32(e_va, end_v) && end_v > entry_v) {
                parsed.push_back(VjV11SymbolEntry{entry_v, end_v, std::string(name)});
            }
        }
        pos = rb + 1u;
    }
    set_symbols(std::move(parsed));
    return symbols_.size();
}

void VjV11HotspotProfiler::reset_samples() noexcept {
    step_counter_ = 0ull;
    total_samples_ = 0ull;
    dropped_samples_ = 0ull;
    table_.fill(Slot{0u, 0ull});
}

void VjV11HotspotProfiler::record_pc_sample(uint32_t pc_va) noexcept {
    ++total_samples_;
    if (pc_va == 0u) {
        ++dropped_samples_;
        return;
    }
    const size_t start = static_cast<size_t>((pc_va >> 2u) * 2654435761u) & kTableMask;
    for (size_t probe = 0u; probe < kTableCapacity; ++probe) {
        const size_t idx = (start + probe) & kTableMask;
        if (table_[idx].pc_va == pc_va) {
            ++table_[idx].count;
            return;
        }
        if (table_[idx].pc_va == 0u) {
            table_[idx].pc_va = pc_va;
            table_[idx].count = 1ull;
            return;
        }
    }
    ++dropped_samples_;
}

const VjV11SymbolEntry* VjV11HotspotProfiler::resolve_symbol(uint32_t pc_va) const noexcept {
    if (symbols_.empty()) {
        return nullptr;
    }
    const auto it = std::upper_bound(
        symbols_.begin(),
        symbols_.end(),
        pc_va,
        [](uint32_t va, const VjV11SymbolEntry& sym) { return va < sym.entry_va; });
    if (it == symbols_.begin()) {
        return nullptr;
    }
    const auto& cand = *(it - 1);
    if (pc_va >= cand.entry_va && pc_va < cand.end_va) {
        return &cand;
    }
    return nullptr;
}

std::vector<VjV11HotspotRecord> VjV11HotspotProfiler::compute_top_hotspots(size_t top_n) const {
    std::unordered_map<uint32_t, VjV11HotspotRecord> agg;
    for (const auto& slot : table_) {
        if (slot.pc_va == 0u || slot.count == 0ull) {
            continue;
        }
        const VjV11SymbolEntry* sym = resolve_symbol(slot.pc_va);
        const uint32_t key_va = (sym != nullptr) ? sym->entry_va : slot.pc_va;
        auto& rec = agg[key_va];
        if (rec.sample_count == 0ull) {
            rec.entry_va = key_va;
            if (sym != nullptr) {
                rec.symbol_name = sym->name;
            } else {
                std::ostringstream oss;
                oss << "sub_0x" << std::hex << std::uppercase << std::setw(8) << std::setfill('0') << key_va;
                rec.symbol_name = oss.str();
            }
        }
        rec.sample_count += slot.count;
    }

    std::vector<VjV11HotspotRecord> out;
    out.reserve(agg.size());
    const double denom = (total_samples_ > 0ull) ? static_cast<double>(total_samples_) : 1.0;
    for (auto& kv : agg) {
        kv.second.percentage = (static_cast<double>(kv.second.sample_count) * 100.0) / denom;
        out.push_back(std::move(kv.second));
    }
    std::sort(out.begin(), out.end(), [](const VjV11HotspotRecord& a, const VjV11HotspotRecord& b) {
        if (a.sample_count != b.sample_count) {
            return a.sample_count > b.sample_count;
        }
        return a.entry_va < b.entry_va;
    });
    if (out.size() > top_n) {
        out.resize(top_n);
    }
    return out;
}

std::string VjV11HotspotProfiler::export_json_report(size_t top_n) const {
    const auto top = compute_top_hotspots(top_n);
    std::ostringstream oss;
    oss << "{\n"
        << "  \"schema_version\": \"11.0\",\n"
        << "  \"sample_stride\": " << stride_ << ",\n"
        << "  \"total_samples\": " << total_samples_ << ",\n"
        << "  \"dropped_samples\": " << dropped_samples_ << ",\n"
        << "  \"hotspots\": [\n";
    for (size_t i = 0u; i < top.size(); ++i) {
        const auto& r = top[i];
        oss << "    {\"entry_va\": \"0x" << std::hex << std::uppercase << std::setw(8) << std::setfill('0') << r.entry_va
            << std::dec << "\", \"symbol\": \"" << json_escape(r.symbol_name)
            << "\", \"samples\": " << r.sample_count
            << ", \"percent\": " << std::fixed << std::setprecision(2) << r.percentage << "}"
            << ((i + 1u < top.size()) ? "," : "") << "\n";
    }
    oss << "  ]\n}\n";
    return oss.str();
}

} // namespace vj
