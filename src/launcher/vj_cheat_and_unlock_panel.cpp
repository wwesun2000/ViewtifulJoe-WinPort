#include "vj_cheat_and_unlock_panel.hpp"

#include <algorithm>
#include <cstdio>
#include <sstream>

namespace vj::launcher {

namespace {

std::string trim_sv(std::string_view sv) {
    size_t b = 0u;
    while (b < sv.size() && (sv[b] == ' ' || sv[b] == '\t' || sv[b] == '\r')) { ++b; }
    size_t e = sv.size();
    while (e > b && (sv[e - 1u] == ' ' || sv[e - 1u] == '\t' || sv[e - 1u] == '\r')) { --e; }
    return std::string(sv.substr(b, e - b));
}

} // namespace

void VjCheatAndUnlockModel::reset() {
    toggles_ = TrainerToggleState{};
    cheats_.clear();
}

bool VjCheatAndUnlockModel::parse_hex_u32(std::string_view token, uint32_t& out) noexcept {
    if (token.size() != 8u) {
        return false;
    }
    uint32_t acc = 0u;
    for (char c : token) {
        uint32_t nib = 0u;
        if (c >= '0' && c <= '9') {
            nib = static_cast<uint32_t>(c - '0');
        } else if (c >= 'A' && c <= 'F') {
            nib = static_cast<uint32_t>(10 + (c - 'A'));
        } else if (c >= 'a' && c <= 'f') {
            nib = static_cast<uint32_t>(10 + (c - 'a'));
        } else {
            return false;
        }
        acc = (acc << 4u) | nib;
    }
    out = acc;
    return true;
}

GeckoValidationResult VjCheatAndUnlockModel::validate_gecko_code_block(std::string_view code_text) {
    GeckoValidationResult res{};
    size_t pos = 0u;

    while (pos < code_text.size()) {
        const size_t nl = code_text.find('\n', pos);
        const std::string line = trim_sv(nl == std::string_view::npos ? code_text.substr(pos) : code_text.substr(pos, nl - pos));
        pos = (nl == std::string_view::npos) ? code_text.size() : (nl + 1u);

        if (line.empty() || line[0] == '#' || (line.size() >= 2u && line[0] == '/' && line[1] == '/')) {
            continue;
        }

        // Split on whitespace into exactly two 8-hex-digit words
        const size_t sp = line.find_first_of(" \t");
        if (sp == std::string::npos) {
            res.error = "Gecko line must contain two 8-digit hex words separated by whitespace";
            return res;
        }
        const std::string_view w0_sv = std::string_view(line).substr(0u, sp);
        const std::string      w1_str = trim_sv(std::string_view(line).substr(sp + 1u));
        if (w1_str.find_first_of(" \t") != std::string::npos) {
            res.error = "Unexpected extra tokens on Gecko code line";
            return res;
        }

        uint32_t w0 = 0u;
        uint32_t w1 = 0u;
        if (!parse_hex_u32(w0_sv, w0) || !parse_hex_u32(w1_str, w1)) {
            res.error = "Invalid 8-digit hex token in Gecko code line";
            return res;
        }

        const uint8_t  opcode = static_cast<uint8_t>((w0 >> 25u) << 1u);
        const uint32_t offset = w0 & 0x01FFFFFFu;

        GeckoWriteWidth width = GeckoWriteWidth::Write32;
        if (opcode == 0x00u) {
            width = GeckoWriteWidth::Write8;
        } else if (opcode == 0x02u) {
            width = GeckoWriteWidth::Write16;
        } else if (opcode == 0x04u) {
            width = GeckoWriteWidth::Write32;
        } else {
            res.error = "Unsupported or unsafe Gecko opcode (only 00/02/04 MEM1 RAM writes allowed)";
            return res;
        }

        const uint32_t byte_w = static_cast<uint32_t>(width);
        if ((offset % byte_w) != 0u) {
            res.error = "Gecko write offset is not naturally aligned";
            return res;
        }
        if (offset < kGcMem1MinSafeOffset || offset > kGcMem1MaxSizeBytes || byte_w > (kGcMem1MaxSizeBytes - offset)) {
            res.error = "Gecko write target outside safe GameCube MEM1 bounds";
            return res;
        }

        res.lines.push_back(GeckoCodeLine{ width, offset, w1 });
    }

    if (res.lines.empty()) {
        res.error = "Gecko code block contains no executable lines";
        return res;
    }

    res.ok = true;
    return res;
}

bool VjCheatAndUnlockModel::add_user_cheat(
    std::string id,
    std::string name,
    std::string_view code_text,
    bool enabled,
    std::string& err_msg
) {
    err_msg.clear();
    if (id.empty() || name.empty()) {
        err_msg = "Cheat id and name must not be empty";
        return false;
    }
    for (const auto& existing : cheats_) {
        if (existing.id == id) {
            err_msg = "Duplicate cheat id";
            return false;
        }
    }
    const auto val = validate_gecko_code_block(code_text);
    if (!val.ok) {
        err_msg = val.error;
        return false;
    }
    cheats_.push_back(GeckoCheatEntry{ std::move(id), std::move(name), enabled, val.lines });
    return true;
}

bool VjCheatAndUnlockModel::set_cheat_enabled(std::string_view id, bool enabled) noexcept {
    for (auto& c : cheats_) {
        if (c.id == id) {
            c.enabled = enabled;
            return true;
        }
    }
    return false;
}

bool VjCheatAndUnlockModel::remove_cheat(std::string_view id) {
    const auto it = std::remove_if(cheats_.begin(), cheats_.end(), [&](const GeckoCheatEntry& e) {
        return e.id == id;
    });
    if (it == cheats_.end()) {
        return false;
    }
    cheats_.erase(it, cheats_.end());
    return true;
}

std::vector<GeckoCodeLine> VjCheatAndUnlockModel::collect_active_writes() const {
    std::vector<GeckoCodeLine> out;
    if (!toggles_.enable_gecko_engine) {
        return out;
    }
    for (const auto& c : cheats_) {
        if (c.enabled) {
            out.insert(out.end(), c.lines.begin(), c.lines.end());
        }
    }
    return out;
}

std::string VjCheatAndUnlockModel::serialize_config_text() const {
    std::ostringstream oss;
    oss << "infinite_vfx=" << (toggles_.infinite_vfx ? 1 : 0) << "\n";
    oss << "god_mode=" << (toggles_.god_mode ? 1 : 0) << "\n";
    oss << "unlock_sweet_mode=" << (toggles_.unlock_sweet_mode ? 1 : 0) << "\n";
    oss << "unlock_v_rated=" << (toggles_.unlock_v_rated ? 1 : 0) << "\n";
    oss << "unlock_ultra_v_rated=" << (toggles_.unlock_ultra_v_rated ? 1 : 0) << "\n";
    oss << "unlock_all_characters=" << (toggles_.unlock_all_characters ? 1 : 0) << "\n";
    oss << "enable_gecko_engine=" << (toggles_.enable_gecko_engine ? 1 : 0) << "\n";

    char hex_buf[32];
    for (const auto& c : cheats_) {
        oss << "cheat=" << c.id << "|" << c.name << "|" << (c.enabled ? 1 : 0) << "|";
        for (size_t i = 0u; i < c.lines.size(); ++i) {
            const uint8_t op = (c.lines[i].width == GeckoWriteWidth::Write8)
                                   ? 0x00u
                                   : ((c.lines[i].width == GeckoWriteWidth::Write16) ? 0x02u : 0x04u);
            const uint32_t w0 = (static_cast<uint32_t>(op) << 24u) | (c.lines[i].mem1_offset & 0x01FFFFFFu);
            std::snprintf(hex_buf, sizeof(hex_buf), "%08X %08X", w0, c.lines[i].value);
            if (i > 0u) { oss << ";"; }
            oss << hex_buf;
        }
        oss << "\n";
    }
    return oss.str();
}

bool VjCheatAndUnlockModel::deserialize_config_text(std::string_view text, std::string& err_msg) {
    err_msg.clear();
    VjCheatAndUnlockModel tmp{};
    size_t pos = 0u;

    while (pos < text.size()) {
        const size_t nl = text.find('\n', pos);
        const std::string line = trim_sv(nl == std::string_view::npos ? text.substr(pos) : text.substr(pos, nl - pos));
        pos = (nl == std::string_view::npos) ? text.size() : (nl + 1u);
        if (line.empty() || line[0] == '#') {
            continue;
        }
        const size_t eq = line.find('=');
        if (eq == std::string::npos) {
            err_msg = "Malformed config line";
            return false;
        }
        const std::string key = line.substr(0u, eq);
        const std::string val = line.substr(eq + 1u);

        if (key == "infinite_vfx")               { tmp.toggles_.infinite_vfx          = (val == "1"); }
        else if (key == "god_mode")              { tmp.toggles_.god_mode              = (val == "1"); }
        else if (key == "unlock_sweet_mode")     { tmp.toggles_.unlock_sweet_mode     = (val == "1"); }
        else if (key == "unlock_v_rated")        { tmp.toggles_.unlock_v_rated        = (val == "1"); }
        else if (key == "unlock_ultra_v_rated")  { tmp.toggles_.unlock_ultra_v_rated  = (val == "1"); }
        else if (key == "unlock_all_characters") { tmp.toggles_.unlock_all_characters = (val == "1"); }
        else if (key == "enable_gecko_engine")   { tmp.toggles_.enable_gecko_engine   = (val == "1"); }
        else if (key == "cheat") {
            const size_t p1 = val.find('|');
            const size_t p2 = (p1 != std::string::npos) ? val.find('|', p1 + 1u) : std::string::npos;
            const size_t p3 = (p2 != std::string::npos) ? val.find('|', p2 + 1u) : std::string::npos;
            if (p3 == std::string::npos) {
                err_msg = "Malformed cheat record";
                return false;
            }
            const std::string cid   = val.substr(0u, p1);
            const std::string cname = val.substr(p1 + 1u, p2 - p1 - 1u);
            const bool en           = (val.substr(p2 + 1u, p3 - p2 - 1u) == "1");
            std::string code_block  = val.substr(p3 + 1u);
            std::replace(code_block.begin(), code_block.end(), ';', '\n');
            if (!tmp.add_user_cheat(cid, cname, code_block, en, err_msg)) {
                return false;
            }
        }
    }

    *this = std::move(tmp);
    return true;
}

} // namespace vj::launcher
