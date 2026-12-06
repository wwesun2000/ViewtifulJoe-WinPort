#include "vj_v15_pc_hotspot_profiler.hpp"

#include <algorithm>
#include <charconv>
#include <string_view>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace vj::runtime {

namespace {

std::string format_hex_u32(uint32_t val) {
    std::ostringstream oss;
    oss << "0x" << std::uppercase << std::hex << std::setw(8) << std::setfill('0') << val;
    return oss.str();
}

} // namespace

void VjV15PcHotspotProfiler::set_enabled(bool enable) {
    enabled_ = enable;
    if (enabled_ && pc_hits_.empty()) {
        pc_hits_.assign(kProfileSlots, 0u);
        call_hits_.assign(kProfileSlots, 0u);
        interpreted_hits_.assign(kProfileSlots, 0u);
    }
}

void VjV15PcHotspotProfiler::reset_counts() noexcept {
    total_recorded_insns_ = 0u;
    if (!pc_hits_.empty()) {
        std::fill(pc_hits_.begin(), pc_hits_.end(), 0u);
    }
    if (!call_hits_.empty()) {
        std::fill(call_hits_.begin(), call_hits_.end(), 0u);
        std::fill(interpreted_hits_.begin(), interpreted_hits_.end(), 0u);
    }
}

void VjV15PcHotspotProfiler::load_symbol_entries(const std::vector<uint32_t>& sorted_entries) {
    symbol_entries_.clear();
    symbol_entries_.reserve(sorted_entries.size());
    for (const uint32_t pc : sorted_entries) {
        if ((pc & 3u) == 0u && pc >= kProfileBase && pc < kProfileEnd) {
            symbol_entries_.push_back(pc);
        }
    }
    std::sort(symbol_entries_.begin(), symbol_entries_.end());
    symbol_entries_.erase(std::unique(symbol_entries_.begin(), symbol_entries_.end()), symbol_entries_.end());
}

bool VjV15PcHotspotProfiler::load_symbol_entries_from_json(const std::string& json_path) {
    std::ifstream in(json_path);
    if (!in.is_open()) {
        return false;
    }
    std::ostringstream buf;
    buf << in.rdbuf();
    const std::string content = buf.str();

    std::vector<uint32_t> parsed;
    // The repository manifest stores decimal "address" fields in "symbols".
    // Synthetic/compact manifests store numeric or quoted PCs in "entries".
    size_t key = content.find("\"symbols\"");
    const bool objects = key != std::string::npos;
    if (!objects) key = content.find("\"entries\"");
    if (key == std::string::npos) return false;
    const size_t open = content.find('[', key);
    if (open == std::string::npos) return false;
    const size_t end = content.find(']', open + 1);
    if (end == std::string::npos) return false;
    const std::string_view array(content.data() + open + 1, end - open - 1);
    size_t pos = 0;
    while (pos < array.size()) {
        if (objects) {
            pos = array.find("\"address\"", pos);
            if (pos == std::string_view::npos) break;
            pos = array.find(':', pos + 9);
            if (pos == std::string_view::npos) return false;
            ++pos;
        }
        pos = array.find_first_not_of(" \r\n\t,\"", pos);
        if (pos == std::string_view::npos) break;
        const bool hex = array.substr(pos, 2) == "0x" || array.substr(pos, 2) == "0X";
        if (hex) pos += 2;
        uint32_t pc = 0;
        const auto [next, err] = std::from_chars(array.data() + pos, array.data() + array.size(),
                                                 pc, hex ? 16 : 10);
        if (err != std::errc{}) return false;
        parsed.push_back(pc);
        pos = static_cast<size_t>(next - array.data());
    }
    load_symbol_entries(parsed);
    return !symbol_entries_.empty();
}

std::vector<VjHotFunctionEntry> VjV15PcHotspotProfiler::top_functions(size_t limit) const {
    std::vector<VjHotFunctionEntry> results;
    if (pc_hits_.empty() || total_recorded_insns_ == 0u) {
        return results;
    }

    if (!symbol_entries_.empty()) {
        results.reserve(symbol_entries_.size());
        for (size_t idx = 0u; idx < symbol_entries_.size(); ++idx) {
            const uint32_t start_pc = symbol_entries_[idx];
            const uint32_t end_pc = (idx + 1u < symbol_entries_.size()) ? symbol_entries_[idx + 1u] : kProfileEnd;
            const size_t start_slot = static_cast<size_t>((start_pc - kProfileBase) >> 2u);
            const size_t end_slot   = static_cast<size_t>((end_pc - kProfileBase) >> 2u);
            uint64_t insn_sum = 0u, interp_sum = 0u;
            for (size_t s = start_slot; s < end_slot; ++s) {
                insn_sum += pc_hits_[s];
                interp_sum += interpreted_hits_[s];
            }
            const uint64_t calls = call_hits_[start_slot];
            if (insn_sum > 0u || calls > 0u) {
                VjHotFunctionEntry e{};
                e.entry_pc    = start_pc;
                e.total_insns = insn_sum;
                e.interpreted_insns = interp_sum;
                e.call_count  = calls;
                results.push_back(e);
            }
        }
    } else {
        for (size_t s = 0u; s < pc_hits_.size(); ++s) {
            if (pc_hits_[s] > 0u || call_hits_[s] > 0u) {
                VjHotFunctionEntry e{};
                e.entry_pc    = kProfileBase + static_cast<uint32_t>(s << 2u);
                e.total_insns = pc_hits_[s];
                e.interpreted_insns = interpreted_hits_[s];
                e.call_count  = call_hits_[s];
                results.push_back(e);
            }
        }
    }

    std::sort(results.begin(), results.end(), [](const VjHotFunctionEntry& a, const VjHotFunctionEntry& b) {
        if (a.total_insns != b.total_insns) return a.total_insns > b.total_insns;
        if (a.call_count != b.call_count) return a.call_count > b.call_count;
        return a.entry_pc < b.entry_pc;
    });

    uint64_t denom = 0u;
    for (const auto& e : results) {
        denom += e.total_insns;
    }
    if (denom == 0u) {
        denom = total_recorded_insns_;
    }

    double cumulative = 0.0;
    for (auto& e : results) {
        e.share_percent = (denom > 0u) ? (static_cast<double>(e.total_insns) * 100.0 / static_cast<double>(denom)) : 0.0;
        cumulative += e.share_percent;
        e.cumulative_percent = (cumulative > 100.0) ? 100.0 : cumulative;
    }

    if (limit > 0u && results.size() > limit) {
        results.resize(limit);
    }
    return results;
}

std::string VjV15PcHotspotProfiler::to_json(size_t limit) const {
    const auto entries = top_functions(limit);
    std::ostringstream oss;
    oss << "{\n"
        << "  \"schema_version\": 1,\n"
        << "  \"total_recorded_insns\": " << total_recorded_insns_ << ",\n"
        << "  \"symbol_count\": " << symbol_entries_.size() << ",\n"
        << "  \"hot_functions\": [\n";
    for (size_t i = 0u; i < entries.size(); ++i) {
        const auto& e = entries[i];
        oss << "    {"
            << "\"entry_pc\": \"" << format_hex_u32(e.entry_pc) << "\", "
            << "\"total_insns\": " << e.total_insns << ", "
            << "\"interpreted_insns\": " << e.interpreted_insns << ", "
            << "\"call_count\": " << e.call_count << ", "
            << "\"share_percent\": " << std::fixed << std::setprecision(4) << e.share_percent << ", "
            << "\"cumulative_percent\": " << std::fixed << std::setprecision(4) << e.cumulative_percent
            << "}";
        if (i + 1u < entries.size()) {
            oss << ",";
        }
        oss << "\n";
    }
    oss << "  ]\n"
        << "}\n";
    return oss.str();
}

bool VjV15PcHotspotProfiler::write_json_file(const std::string& path, size_t limit) const {
    std::ofstream out(path);
    if (!out.is_open()) {
        return false;
    }
    out << to_json(limit);
    return out.good();
}

} // namespace vj::runtime
