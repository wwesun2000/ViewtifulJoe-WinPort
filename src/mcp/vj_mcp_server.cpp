#include "vj_mcp_server.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <iomanip>
#include <map>
#include <sstream>

namespace vj::mcp {

bool IMcpDebugTarget::mcp_read_be_range(
    uint32_t vaddr,
    uint32_t length,
    std::vector<uint8_t>& out_bytes,
    std::string& out_err
) const {
    out_bytes.clear();
    if (length == 0u || length > McpStdioServer::kMaxReadRangeBytes) {
        out_err = "length must be between 1 and 256 bytes";
        return false;
    }
    out_bytes.reserve(length);

    uint32_t cached_word_addr = 0xFFFFFFFFu;
    uint32_t cached_word_val = 0u;
    for (uint32_t i = 0u; i < length; ++i) {
        const uint32_t cur_addr = vaddr + i;
        const uint32_t aligned = cur_addr & ~3u;
        if (aligned != cached_word_addr) {
            if (!mcp_read_be_u32(aligned, cached_word_val, out_err)) {
                out_bytes.clear();
                return false;
            }
            cached_word_addr = aligned;
        }
        const uint32_t lane = cur_addr & 3u;
        const uint32_t shift = (3u - lane) * 8u;
        out_bytes.push_back(static_cast<uint8_t>((cached_word_val >> shift) & 0xFFu));
    }
    return true;
}

L10nDiagInfo IMcpDebugTarget::mcp_l10n_diag() const {
    const GxDiagInfo gx = mcp_gx_diag();
    L10nDiagInfo info{};
    info.overlay_enabled    = true;
    info.active_locale      = "zh_CN";
    info.overlay_text_count = gx.overlay_text_count;
    info.dictionary_entries = 0u;
    info.frame_count        = gx.frame_count;
    return info;
}

AudioDiagInfo IMcpDebugTarget::mcp_audio_diag() const {
    AudioDiagInfo info{};
    info.sample_rate_hz = 32000u;
    info.active_voices  = 0u;
    info.mixed_frames   = static_cast<uint64_t>(mcp_gx_diag().frame_count);
    info.muted          = false;
    info.master_volume  = 1.0f;
    return info;
}

RuntimeDiagInfo IMcpDebugTarget::mcp_runtime_diag() const {
    const RegSnapshot regs = mcp_read_regs();
    const GxDiagInfo gx = mcp_gx_diag();

    RuntimeDiagInfo info{};
    info.pc                        = regs.pc;
    info.frame_count               = regs.frame_count;
    info.insn_count                = regs.insn_count;
    info.arena_lo                  = 0u;
    info.arena_hi                  = 0u;
    info.free_arena_bytes          = 0u;
    info.pending_dvd_callbacks     = 0u;
    info.submitted_gx_draw_batches = (gx.fifo_writes > 0u) ? 1u : 0u;
    if (regs.pc != 0u) {
        OsThreadDiagEntry main_th{};
        main_th.thread_va = 0u;
        main_th.priority  = 16;
        main_th.state     = "RUNNING";
        main_th.pc        = regs.pc;
        main_th.stack_ptr = regs.r[1];
        info.threads.push_back(std::move(main_th));
        info.active_thread_count = 1u;
    }
    return info;
}

namespace {

// Lightweight zero-dependency JSON DOM for embedded --mcp-stdio server.
struct JsonValue;
using JsonObject = std::map<std::string, JsonValue>;
using JsonArray  = std::vector<JsonValue>;

struct JsonValue {
    enum class Kind { Null, Bool, Int, Double, String, Array, Object };
    Kind kind = Kind::Null;
    bool bool_val = false;
    int64_t int_val = 0;
    double double_val = 0.0;
    std::string str_val;
    JsonArray arr_val;
    JsonObject obj_val;

    static JsonValue make_null() { return JsonValue{}; }
    static JsonValue make_bool(bool b) { JsonValue v; v.kind = Kind::Bool; v.bool_val = b; return v; }
    static JsonValue make_int(int64_t n) { JsonValue v; v.kind = Kind::Int; v.int_val = n; return v; }
    static JsonValue make_double(double d) { JsonValue v; v.kind = Kind::Double; v.double_val = d; return v; }
    static JsonValue make_string(std::string s) { JsonValue v; v.kind = Kind::String; v.str_val = std::move(s); return v; }
    static JsonValue make_array(JsonArray a = {}) { JsonValue v; v.kind = Kind::Array; v.arr_val = std::move(a); return v; }
    static JsonValue make_object(JsonObject o = {}) { JsonValue v; v.kind = Kind::Object; v.obj_val = std::move(o); return v; }

    bool is_object() const { return kind == Kind::Object; }
    bool is_string() const { return kind == Kind::String; }
    bool is_null() const { return kind == Kind::Null; }

    const JsonValue* find(const std::string& key) const {
        if (kind != Kind::Object) return nullptr;
        auto it = obj_val.find(key);
        return (it != obj_val.end()) ? &it->second : nullptr;
    }
};

class JsonParser {
public:
    explicit JsonParser(const std::string& src) : src_(src) {}

    bool parse(JsonValue& out) {
        skip_ws();
        if (!parse_value(out)) return false;
        skip_ws();
        return pos_ == src_.size();
    }

private:
    void skip_ws() {
        while (pos_ < src_.size() && std::isspace(static_cast<unsigned char>(src_[pos_]))) {
            ++pos_;
        }
    }

    bool parse_value(JsonValue& out) {
        skip_ws();
        if (pos_ >= src_.size()) return false;
        const char ch = src_[pos_];
        if (ch == '{') return parse_object(out);
        if (ch == '[') return parse_array(out);
        if (ch == '"') {
            std::string s;
            if (!parse_string(s)) return false;
            out = JsonValue::make_string(std::move(s));
            return true;
        }
        if (ch == 't' && src_.compare(pos_, 4, "true") == 0) {
            pos_ += 4;
            out = JsonValue::make_bool(true);
            return true;
        }
        if (ch == 'f' && src_.compare(pos_, 5, "false") == 0) {
            pos_ += 5;
            out = JsonValue::make_bool(false);
            return true;
        }
        if (ch == 'n' && src_.compare(pos_, 4, "null") == 0) {
            pos_ += 4;
            out = JsonValue::make_null();
            return true;
        }
        if (ch == '-' || std::isdigit(static_cast<unsigned char>(ch))) {
            return parse_number(out);
        }
        return false;
    }

    bool parse_object(JsonValue& out) {
        ++pos_; // '{'
        JsonObject obj;
        skip_ws();
        if (pos_ < src_.size() && src_[pos_] == '}') {
            ++pos_;
            out = JsonValue::make_object(std::move(obj));
            return true;
        }
        while (pos_ < src_.size()) {
            skip_ws();
            if (pos_ >= src_.size() || src_[pos_] != '"') return false;
            std::string key;
            if (!parse_string(key)) return false;
            skip_ws();
            if (pos_ >= src_.size() || src_[pos_] != ':') return false;
            ++pos_;
            JsonValue val;
            if (!parse_value(val)) return false;
            obj[std::move(key)] = std::move(val);
            skip_ws();
            if (pos_ < src_.size() && src_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (pos_ < src_.size() && src_[pos_] == '}') {
                ++pos_;
                out = JsonValue::make_object(std::move(obj));
                return true;
            }
            return false;
        }
        return false;
    }

    bool parse_array(JsonValue& out) {
        ++pos_; // '['
        JsonArray arr;
        skip_ws();
        if (pos_ < src_.size() && src_[pos_] == ']') {
            ++pos_;
            out = JsonValue::make_array(std::move(arr));
            return true;
        }
        while (pos_ < src_.size()) {
            JsonValue elem;
            if (!parse_value(elem)) return false;
            arr.push_back(std::move(elem));
            skip_ws();
            if (pos_ < src_.size() && src_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (pos_ < src_.size() && src_[pos_] == ']') {
                ++pos_;
                out = JsonValue::make_array(std::move(arr));
                return true;
            }
            return false;
        }
        return false;
    }

    bool parse_string(std::string& out) {
        if (pos_ >= src_.size() || src_[pos_] != '"') return false;
        ++pos_;
        out.clear();
        while (pos_ < src_.size()) {
            char c = src_[pos_++];
            if (c == '"') return true;
            if (c == '\\') {
                if (pos_ >= src_.size()) return false;
                char esc = src_[pos_++];
                switch (esc) {
                    case '"':  out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/':  out.push_back('/'); break;
                    case 'b':  out.push_back('\b'); break;
                    case 'f':  out.push_back('\f'); break;
                    case 'n':  out.push_back('\n'); break;
                    case 'r':  out.push_back('\r'); break;
                    case 't':  out.push_back('\t'); break;
                    case 'u': {
                        if (pos_ + 4 > src_.size()) return false;
                        unsigned int cp = 0;
                        for (int i = 0; i < 4; ++i) {
                            char h = src_[pos_++];
                            cp <<= 4;
                            if (h >= '0' && h <= '9') cp |= static_cast<unsigned int>(h - '0');
                            else if (h >= 'a' && h <= 'f') cp |= static_cast<unsigned int>(h - 'a' + 10);
                            else if (h >= 'A' && h <= 'F') cp |= static_cast<unsigned int>(h - 'A' + 10);
                            else return false;
                        }
                        if (cp < 0x80u) {
                            out.push_back(static_cast<char>(cp));
                        } else if (cp < 0x800u) {
                            out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
                            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
                        } else {
                            out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
                            out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
                            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
                        }
                        break;
                    }
                    default:
                        return false;
                }
            } else {
                out.push_back(c);
            }
        }
        return false;
    }

    bool parse_number(JsonValue& out) {
        const size_t start = pos_;
        bool is_float = false;
        if (src_[pos_] == '-') ++pos_;
        while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) ++pos_;
        if (pos_ < src_.size() && src_[pos_] == '.') {
            is_float = true;
            ++pos_;
            while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) ++pos_;
        }
        if (pos_ < src_.size() && (src_[pos_] == 'e' || src_[pos_] == 'E')) {
            is_float = true;
            ++pos_;
            if (pos_ < src_.size() && (src_[pos_] == '+' || src_[pos_] == '-')) ++pos_;
            while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) ++pos_;
        }
        const std::string token = src_.substr(start, pos_ - start);
        if (token.empty() || token == "-") return false;
        if (is_float) {
            out = JsonValue::make_double(std::strtod(token.c_str(), nullptr));
        } else {
            out = JsonValue::make_int(std::strtoll(token.c_str(), nullptr, 10));
        }
        return true;
    }

    const std::string& src_;
    size_t pos_ = 0;
};

std::string json_escape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    out.push_back('"');
    for (unsigned char c : s) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20u) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned int>(c));
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    out.push_back('"');
    return out;
}

std::string json_serialize(const JsonValue& v) {
    switch (v.kind) {
        case JsonValue::Kind::Null:
            return "null";
        case JsonValue::Kind::Bool:
            return v.bool_val ? "true" : "false";
        case JsonValue::Kind::Int:
            return std::to_string(v.int_val);
        case JsonValue::Kind::Double: {
            std::ostringstream oss;
            oss << std::setprecision(7) << v.double_val;
            return oss.str();
        }
        case JsonValue::Kind::String:
            return json_escape(v.str_val);
        case JsonValue::Kind::Array: {
            std::string out = "[";
            for (size_t i = 0; i < v.arr_val.size(); ++i) {
                if (i > 0) out.push_back(',');
                out += json_serialize(v.arr_val[i]);
            }
            out.push_back(']');
            return out;
        }
        case JsonValue::Kind::Object: {
            std::string out = "{";
            bool first = true;
            for (const auto& kv : v.obj_val) {
                if (!first) out.push_back(',');
                first = false;
                out += json_escape(kv.first);
                out.push_back(':');
                out += json_serialize(kv.second);
            }
            out.push_back('}');
            return out;
        }
    }
    return "null";
}

std::string format_hex32(uint32_t v) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "0x%08X", v);
    return std::string(buf);
}

std::string format_hex64(uint64_t v) {
    char buf[24];
    std::snprintf(buf, sizeof(buf), "0x%016llX", static_cast<unsigned long long>(v));
    return std::string(buf);
}

std::string format_hex_bytes(const std::vector<uint8_t>& bytes) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(bytes.size() * 2u);
    for (uint8_t b : bytes) {
        out.push_back(kHex[(b >> 4) & 0x0Fu]);
        out.push_back(kHex[b & 0x0Fu]);
    }
    return out;
}

bool extract_u32(const JsonValue* v, uint32_t& out) {
    if (!v) return false;
    if (v->kind == JsonValue::Kind::Int) {
        out = static_cast<uint32_t>(v->int_val);
        return true;
    }
    if (v->kind == JsonValue::Kind::String && !v->str_val.empty()) {
        char* endp = nullptr;
        unsigned long long parsed = std::strtoull(v->str_val.c_str(), &endp, 0);
        if (endp && *endp == '\0') {
            out = static_cast<uint32_t>(parsed);
            return true;
        }
    }
    return false;
}

int32_t extract_i32_or(const JsonValue* obj, const std::string& key, int32_t fallback) {
    if (!obj) return fallback;
    const JsonValue* v = obj->find(key);
    if (!v) return fallback;
    if (v->kind == JsonValue::Kind::Int) return static_cast<int32_t>(v->int_val);
    if (v->kind == JsonValue::Kind::Double) return static_cast<int32_t>(v->double_val);
    if (v->kind == JsonValue::Kind::String && !v->str_val.empty()) {
        return static_cast<int32_t>(std::strtol(v->str_val.c_str(), nullptr, 0));
    }
    return fallback;
}

std::string extract_str_or(const JsonValue* obj, const std::string& key, const std::string& fallback = "") {
    if (!obj) return fallback;
    const JsonValue* v = obj->find(key);
    return (v && v->is_string()) ? v->str_val : fallback;
}

JsonValue make_tool_spec(const std::string& name, const std::string& desc, const JsonObject& props) {
    JsonObject schema;
    schema["type"] = JsonValue::make_string("object");
    schema["properties"] = JsonValue::make_object(props);

    JsonObject tool;
    tool["name"] = JsonValue::make_string(name);
    tool["description"] = JsonValue::make_string(desc);
    tool["inputSchema"] = JsonValue::make_object(std::move(schema));
    return JsonValue::make_object(std::move(tool));
}

JsonValue prop_desc(const std::string& type, const std::string& desc) {
    JsonObject p;
    p["type"] = JsonValue::make_string(type);
    p["description"] = JsonValue::make_string(desc);
    return JsonValue::make_object(std::move(p));
}

JsonValue build_tools_list() {
    JsonArray tools;
    tools.push_back(make_tool_spec("boot", "Mount user ISO/GCM and load main.dol into big-endian GameCube MEM1.", {
        {"iso_path", prop_desc("string", "Optional path to .iso/.gcm image (auto-detects root ISO if omitted)")}
    }));
    tools.push_back(make_tool_spec("reset", "Reset PPC CPU registers, frame counters, GX diagnostics, and reload DOL entry point.", {}));
    tools.push_back(make_tool_spec("step_frames", "Advance emulated runtime by N frames in headless/debug mode.", {
        {"frames", prop_desc("integer", "Number of frames to step (default 1)")},
        {"max_insns_per_frame", prop_desc("integer", "Instruction budget per stepped frame (default 10000)")}
    }));
    tools.push_back(make_tool_spec("inject_pad", "Inject virtual GameCube controller state for a given port (0..3).", {
        {"port", prop_desc("integer", "Controller port 0..3")},
        {"buttons", prop_desc("integer", "GameCube PAD button bitmask")},
        {"stick_x", prop_desc("integer", "Main analog stick X (-128..127)")},
        {"stick_y", prop_desc("integer", "Main analog stick Y (-128..127)")},
        {"cstick_x", prop_desc("integer", "C-stick X (-128..127)")},
        {"cstick_y", prop_desc("integer", "C-stick Y (-128..127)")},
        {"trigger_l", prop_desc("integer", "Left analog trigger (0..255)")},
        {"trigger_r", prop_desc("integer", "Right analog trigger (0..255)")}
    }));
    tools.push_back(make_tool_spec("framebuffer_info", "Inspect current XFB/offscreen framebuffer dimensions, frame count, and FNV-1a pixel hash.", {}));
    tools.push_back(make_tool_spec("screenshot", "Capture current framebuffer to an uncompressed 24-bit BMP file and return metadata.", {
        {"path", prop_desc("string", "Output BMP path (default build/runtime/mcp_frame.bmp)")}
    }));
    tools.push_back(make_tool_spec("read_be_u32", "Read a big-endian 32-bit word from GameCube virtual memory (MEM1/ARAM/MMIO).", {
        {"address", prop_desc("string", "32-bit GameCube virtual address (integer or hex string)")}
    }));
    tools.push_back(make_tool_spec("write_be_u32", "Write a big-endian 32-bit word into GameCube virtual memory (MEM1/ARAM/MMIO).", {
        {"address", prop_desc("string", "32-bit GameCube virtual address (integer or hex string)")},
        {"value", prop_desc("string", "32-bit unsigned value (integer or hex string)")}
    }));
    tools.push_back(make_tool_spec("read_be_range", "Read a contiguous big-endian byte range (1..256 bytes) from GameCube virtual memory as hex and 32-bit words.", {
        {"address", prop_desc("string", "32-bit GameCube virtual address (integer or hex string)")},
        {"length", prop_desc("integer", "Byte count to read (1..256, default 16)")}
    }));
    tools.push_back(make_tool_spec("read_regs", "Read PowerPC Gekko GPR[0..31], PC, LR, CTR, XER, CR, MSR, and frame/instruction counters.", {}));
    tools.push_back(make_tool_spec("gx_diag", "Inspect GX FIFO traffic, widescreen aspect/ortho bounds, and text overlay diagnostics.", {}));
    tools.push_back(make_tool_spec("l10n_diag", "Inspect localization overlay status, active locale, dictionary entry count, and active text overlay count.", {}));
    tools.push_back(make_tool_spec("audio_diag", "Inspect GameCube AX/DSP audio mixer sample rate, active voices, mixed frames, mute, and volume.", {}));
    tools.push_back(make_tool_spec("iso_info", "Inspect currently mounted GameCube ISO/GCM GameID, revision, DOL entry, and FST count.", {}));
    tools.push_back(make_tool_spec("fst_list", "List files inside the mounted ISO FST matching an optional substring filter.", {
        {"filter", prop_desc("string", "Case-insensitive path substring filter")},
        {"limit", prop_desc("integer", "Maximum entries returned (default 50)")}
    }));
    tools.push_back(make_tool_spec(
        "runtime_diag",
        "Inspect read-only runtime telemetry: current PC, active OSThread count/states, MEM1 arena_lo/arena_hi watermarks, pending DVD callbacks, submitted GXDrawBatch count, and g_sys VFX state.",
        {}
    ));

    JsonObject out;
    out["tools"] = JsonValue::make_array(std::move(tools));
    return JsonValue::make_object(std::move(out));
}

JsonValue execute_tool(IMcpDebugTarget& target, const std::string& name, const JsonValue* args, bool& out_ok) {
    out_ok = true;
    JsonObject res;

    if (name == "boot") {
        const std::string iso_path = extract_str_or(args, "iso_path", "");
        std::string msg;
        out_ok = target.mcp_boot(iso_path, msg);
        const IsoInfo info = target.mcp_iso_info();
        res["ok"] = JsonValue::make_bool(out_ok);
        res["message"] = JsonValue::make_string(msg);
        res["game_id"] = JsonValue::make_string(info.game_id);
        res["title"] = JsonValue::make_string(info.title);
        res["entry_point"] = JsonValue::make_string(format_hex32(info.entry_point));
        res["fst_file_count"] = JsonValue::make_int(static_cast<int64_t>(info.fst_file_count));
        return JsonValue::make_object(std::move(res));
    }

    if (name == "reset") {
        std::string msg;
        out_ok = target.mcp_reset(msg);
        res["ok"] = JsonValue::make_bool(out_ok);
        res["message"] = JsonValue::make_string(msg);
        return JsonValue::make_object(std::move(res));
    }

    if (name == "step_frames") {
        const uint32_t frames = static_cast<uint32_t>(std::clamp(extract_i32_or(args, "frames", 1), 1, 6000));
        const uint32_t budget = static_cast<uint32_t>(std::clamp(extract_i32_or(args, "max_insns_per_frame", 10000), 1, 5000000));
        std::string summary;
        const uint32_t stepped = target.mcp_step_frames(frames, budget, summary);
        const RegSnapshot regs = target.mcp_read_regs();
        res["ok"] = JsonValue::make_bool(true);
        res["frames_stepped"] = JsonValue::make_int(static_cast<int64_t>(stepped));
        res["frame_count"] = JsonValue::make_int(static_cast<int64_t>(regs.frame_count));
        res["pc"] = JsonValue::make_string(format_hex32(regs.pc));
        res["insn_count"] = JsonValue::make_int(static_cast<int64_t>(regs.insn_count));
        res["summary"] = JsonValue::make_string(summary);
        return JsonValue::make_object(std::move(res));
    }

    if (name == "inject_pad") {
        PadInjectState pad{};
        pad.port      = static_cast<uint32_t>(std::clamp(extract_i32_or(args, "port", 0), 0, 3));
        pad.buttons   = static_cast<uint16_t>(extract_i32_or(args, "buttons", 0) & 0xFFFF);
        pad.stick_x   = static_cast<int8_t>(std::clamp(extract_i32_or(args, "stick_x", 0), -128, 127));
        pad.stick_y   = static_cast<int8_t>(std::clamp(extract_i32_or(args, "stick_y", 0), -128, 127));
        pad.cstick_x  = static_cast<int8_t>(std::clamp(extract_i32_or(args, "cstick_x", 0), -128, 127));
        pad.cstick_y  = static_cast<int8_t>(std::clamp(extract_i32_or(args, "cstick_y", 0), -128, 127));
        pad.trigger_l = static_cast<uint8_t>(std::clamp(extract_i32_or(args, "trigger_l", 0), 0, 255));
        pad.trigger_r = static_cast<uint8_t>(std::clamp(extract_i32_or(args, "trigger_r", 0), 0, 255));
        std::string msg;
        out_ok = target.mcp_inject_pad(pad, msg);
        res["ok"] = JsonValue::make_bool(out_ok);
        res["port"] = JsonValue::make_int(static_cast<int64_t>(pad.port));
        res["buttons"] = JsonValue::make_int(static_cast<int64_t>(pad.buttons));
        res["message"] = JsonValue::make_string(msg);
        return JsonValue::make_object(std::move(res));
    }

    if (name == "framebuffer_info") {
        const FramebufferInfo fb = target.mcp_framebuffer_info();
        res["width"] = JsonValue::make_int(static_cast<int64_t>(fb.width));
        res["height"] = JsonValue::make_int(static_cast<int64_t>(fb.height));
        res["format"] = JsonValue::make_string(fb.format);
        res["frame_count"] = JsonValue::make_int(static_cast<int64_t>(fb.frame_count));
        res["hash_fnv1a"] = JsonValue::make_string(format_hex64(fb.hash_fnv1a));
        res["has_pixels"] = JsonValue::make_bool(fb.has_pixels);
        return JsonValue::make_object(std::move(res));
    }

    if (name == "screenshot") {
        const std::string out_path = extract_str_or(args, "path", "build/runtime/mcp_frame.bmp");
        FramebufferInfo fb{};
        std::string err;
        out_ok = target.mcp_save_screenshot_bmp(out_path, fb, err);
        res["ok"] = JsonValue::make_bool(out_ok);
        res["path"] = JsonValue::make_string(out_path);
        res["width"] = JsonValue::make_int(static_cast<int64_t>(fb.width));
        res["height"] = JsonValue::make_int(static_cast<int64_t>(fb.height));
        res["frame_count"] = JsonValue::make_int(static_cast<int64_t>(fb.frame_count));
        res["hash_fnv1a"] = JsonValue::make_string(format_hex64(fb.hash_fnv1a));
        if (!out_ok) res["error"] = JsonValue::make_string(err);
        return JsonValue::make_object(std::move(res));
    }

    if (name == "read_be_u32") {
        uint32_t addr = 0;
        if (!args || !extract_u32(args->find("address"), addr)) {
            out_ok = false;
            res["ok"] = JsonValue::make_bool(false);
            res["error"] = JsonValue::make_string("Missing or invalid 'address' parameter");
            return JsonValue::make_object(std::move(res));
        }
        uint32_t val = 0;
        std::string err;
        out_ok = target.mcp_read_be_u32(addr, val, err);
        res["ok"] = JsonValue::make_bool(out_ok);
        res["address"] = JsonValue::make_string(format_hex32(addr));
        if (out_ok) {
            res["value"] = JsonValue::make_int(static_cast<int64_t>(val));
            res["value_hex"] = JsonValue::make_string(format_hex32(val));
        } else {
            res["error"] = JsonValue::make_string(err);
        }
        return JsonValue::make_object(std::move(res));
    }

    if (name == "write_be_u32") {
        uint32_t addr = 0;
        uint32_t val = 0;
        if (!args || !extract_u32(args->find("address"), addr) || !extract_u32(args->find("value"), val)) {
            out_ok = false;
            res["ok"] = JsonValue::make_bool(false);
            res["error"] = JsonValue::make_string("Missing or invalid 'address'/'value' parameter");
            return JsonValue::make_object(std::move(res));
        }
        std::string err;
        out_ok = target.mcp_write_be_u32(addr, val, err);
        res["ok"] = JsonValue::make_bool(out_ok);
        res["address"] = JsonValue::make_string(format_hex32(addr));
        res["value_hex"] = JsonValue::make_string(format_hex32(val));
        if (!out_ok) res["error"] = JsonValue::make_string(err);
        return JsonValue::make_object(std::move(res));
    }

    if (name == "read_be_range") {
        uint32_t addr = 0u;
        if (!args || !extract_u32(args->find("address"), addr)) {
            out_ok = false;
            res["ok"] = JsonValue::make_bool(false);
            res["error"] = JsonValue::make_string("Missing or invalid 'address' parameter");
            return JsonValue::make_object(std::move(res));
        }
        const int32_t req_len = extract_i32_or(args, "length", 16);
        if (req_len <= 0 || req_len > static_cast<int32_t>(McpStdioServer::kMaxReadRangeBytes)) {
            out_ok = false;
            res["ok"] = JsonValue::make_bool(false);
            res["address"] = JsonValue::make_string(format_hex32(addr));
            res["length"] = JsonValue::make_int(req_len);
            res["error"] = JsonValue::make_string("'length' must be between 1 and 256 bytes");
            return JsonValue::make_object(std::move(res));
        }
        std::vector<uint8_t> bytes;
        std::string err;
        out_ok = target.mcp_read_be_range(addr, static_cast<uint32_t>(req_len), bytes, err);
        res["ok"] = JsonValue::make_bool(out_ok);
        res["address"] = JsonValue::make_string(format_hex32(addr));
        res["length"] = JsonValue::make_int(static_cast<int64_t>(bytes.size()));
        if (out_ok) {
            res["hex"] = JsonValue::make_string(format_hex_bytes(bytes));
            JsonArray words;
            for (size_t i = 0u; i + 4u <= bytes.size(); i += 4u) {
                const uint32_t w =
                    (static_cast<uint32_t>(bytes[i]) << 24) |
                    (static_cast<uint32_t>(bytes[i + 1u]) << 16) |
                    (static_cast<uint32_t>(bytes[i + 2u]) << 8) |
                    static_cast<uint32_t>(bytes[i + 3u]);
                words.push_back(JsonValue::make_string(format_hex32(w)));
            }
            res["words_be"] = JsonValue::make_array(std::move(words));
        } else {
            res["error"] = JsonValue::make_string(err);
        }
        return JsonValue::make_object(std::move(res));
    }

    if (name == "read_regs") {
        const RegSnapshot regs = target.mcp_read_regs();
        res["pc"] = JsonValue::make_string(format_hex32(regs.pc));
        res["lr"] = JsonValue::make_string(format_hex32(regs.lr));
        res["ctr"] = JsonValue::make_string(format_hex32(regs.ctr));
        res["xer"] = JsonValue::make_string(format_hex32(regs.xer));
        res["msr"] = JsonValue::make_string(format_hex32(regs.msr));
        res["cr"] = JsonValue::make_string(format_hex32(regs.cr));
        res["tb_ticks"] = JsonValue::make_int(static_cast<int64_t>(regs.tb_ticks));
        res["insn_count"] = JsonValue::make_int(static_cast<int64_t>(regs.insn_count));
        res["frame_count"] = JsonValue::make_int(static_cast<int64_t>(regs.frame_count));
        JsonArray gprs;
        gprs.reserve(32);
        for (int i = 0; i < 32; ++i) {
            gprs.push_back(JsonValue::make_string(format_hex32(regs.r[i])));
        }
        res["gpr"] = JsonValue::make_array(std::move(gprs));
        return JsonValue::make_object(std::move(res));
    }

    if (name == "gx_diag") {
        const GxDiagInfo gx = target.mcp_gx_diag();
        res["fifo_bytes"] = JsonValue::make_int(static_cast<int64_t>(gx.fifo_bytes));
        res["fifo_writes"] = JsonValue::make_int(static_cast<int64_t>(gx.fifo_writes));
        res["frame_count"] = JsonValue::make_int(static_cast<int64_t>(gx.frame_count));
        res["aspect_mode"] = JsonValue::make_int(static_cast<int64_t>(gx.aspect_mode));
        res["target_aspect"] = JsonValue::make_double(static_cast<double>(gx.target_aspect));
        res["ortho_left"] = JsonValue::make_double(static_cast<double>(gx.ortho_left));
        res["ortho_right"] = JsonValue::make_double(static_cast<double>(gx.ortho_right));
        res["ortho_top"] = JsonValue::make_double(static_cast<double>(gx.ortho_top));
        res["ortho_bottom"] = JsonValue::make_double(static_cast<double>(gx.ortho_bottom));
        res["overlay_text_count"] = JsonValue::make_int(static_cast<int64_t>(gx.overlay_text_count));
        res["gpu_adapter"] = JsonValue::make_string(gx.gpu_adapter);
        res["gpu_hardware_accelerated"] = JsonValue::make_bool(gx.gpu_hardware_accelerated);
        res["gpu_msaa_samples"] = JsonValue::make_int(gx.gpu_msaa_samples);
        res["gpu_cached_states"] = JsonValue::make_int(static_cast<int64_t>(gx.gpu_cached_states));
        res["gpu_texture_hits"] = JsonValue::make_int(static_cast<int64_t>(gx.gpu_texture_hits));
        res["gpu_texture_misses"] = JsonValue::make_int(static_cast<int64_t>(gx.gpu_texture_misses));
        res["gpu_texture_cache_bytes"] = JsonValue::make_int(static_cast<int64_t>(gx.gpu_texture_cache_bytes));
        res["gpu_descriptor_pools"] = JsonValue::make_int(static_cast<int64_t>(gx.gpu_descriptor_pools));
        res["gpu_descriptor_watermark_hits"] = JsonValue::make_int(static_cast<int64_t>(gx.gpu_descriptor_watermark_hits));
        res["gpu_draw_batches"] = JsonValue::make_int(static_cast<int64_t>(gx.gpu_draw_batches));
        res["gpu_triangles"] = JsonValue::make_int(static_cast<int64_t>(gx.gpu_triangles));
        res["gpu_backend"] = JsonValue::make_string(gx.gpu_backend);
        res["dxgi_present_status"] = JsonValue::make_string(gx.dxgi_present_status);
        res["completed_output_frames"] = JsonValue::make_int(static_cast<int64_t>(gx.completed_output_frames));
        res["vi_retraces"] = JsonValue::make_int(gx.vi_retraces);
        res["live_game_frame"] = JsonValue::make_bool(gx.live_game_frame);
        res["windowed"] = JsonValue::make_bool(gx.windowed);
        return JsonValue::make_object(std::move(res));
    }

    if (name == "l10n_diag") {
        const L10nDiagInfo l10n = target.mcp_l10n_diag();
        const IsoInfo iso = target.mcp_iso_info();
        res["ok"] = JsonValue::make_bool(true);
        res["overlay_enabled"] = JsonValue::make_bool(l10n.overlay_enabled);
        res["active_locale"] = JsonValue::make_string(l10n.active_locale);
        res["overlay_text_count"] = JsonValue::make_int(static_cast<int64_t>(l10n.overlay_text_count));
        res["dictionary_entries"] = JsonValue::make_int(static_cast<int64_t>(l10n.dictionary_entries));
        res["translated_font_texels"] = JsonValue::make_int(l10n.translated_font_texels);
        JsonArray candidates;
        for (const auto& c : l10n.unmapped_candidates) {
            JsonObject candidate;
            candidate["content_hash"] = JsonValue::make_string(format_hex64(c.content_hash));
            candidate["width"] = JsonValue::make_int(c.width);
            candidate["height"] = JsonValue::make_int(c.height);
            candidate["gx_format"] = JsonValue::make_int(c.gx_format);
            candidate["seen_count"] = JsonValue::make_int(c.seen_count);
            candidates.push_back(JsonValue::make_object(std::move(candidate)));
        }
        res["unmapped_candidates"] = JsonValue::make_array(std::move(candidates));
        res["frame_count"] = JsonValue::make_int(static_cast<int64_t>(l10n.frame_count));
        res["iso_loaded"] = JsonValue::make_bool(iso.loaded);
        res["game_id"] = JsonValue::make_string(iso.game_id);
        return JsonValue::make_object(std::move(res));
    }

    if (name == "audio_diag") {
        const AudioDiagInfo aud = target.mcp_audio_diag();
        res["ok"] = JsonValue::make_bool(true);
        res["sample_rate_hz"] = JsonValue::make_int(static_cast<int64_t>(aud.sample_rate_hz));
        res["active_voices"] = JsonValue::make_int(static_cast<int64_t>(aud.active_voices));
        res["mixed_frames"] = JsonValue::make_int(static_cast<int64_t>(aud.mixed_frames));
        res["nonzero_samples"] = JsonValue::make_int(static_cast<int64_t>(aud.nonzero_samples));
        res["clipped_samples"] = JsonValue::make_int(static_cast<int64_t>(aud.clipped_samples));
        res["soft_limited_samples"] = JsonValue::make_int(static_cast<int64_t>(aud.soft_limited_samples));
        res["non_finite_samples"] = JsonValue::make_int(static_cast<int64_t>(aud.non_finite_samples));
        res["peak_abs"] = JsonValue::make_double(static_cast<double>(aud.peak_abs));
        res["soft_limiter_active"] = JsonValue::make_bool(aud.soft_limiter_active);
        res["soft_limiter_verified"] = JsonValue::make_bool(aud.soft_limiter_active &&
            aud.nonzero_samples > 0u && aud.clipped_samples == 0u && aud.non_finite_samples == 0u &&
            aud.peak_abs > 0.0f && aud.peak_abs <= 1.0f);
        res["muted"] = JsonValue::make_bool(aud.muted);
        res["master_volume"] = JsonValue::make_double(static_cast<double>(aud.master_volume));
        return JsonValue::make_object(std::move(res));
    }

    if (name == "iso_info") {
        const IsoInfo info = target.mcp_iso_info();
        res["loaded"] = JsonValue::make_bool(info.loaded);
        res["path"] = JsonValue::make_string(info.path);
        res["game_id"] = JsonValue::make_string(info.game_id);
        res["title"] = JsonValue::make_string(info.title);
        res["revision"] = JsonValue::make_int(static_cast<int64_t>(info.revision));
        res["dol_offset"] = JsonValue::make_string(format_hex32(info.dol_offset));
        res["entry_point"] = JsonValue::make_string(format_hex32(info.entry_point));
        res["fst_file_count"] = JsonValue::make_int(static_cast<int64_t>(info.fst_file_count));
        return JsonValue::make_object(std::move(res));
    }

    if (name == "fst_list") {
        const std::string filter = extract_str_or(args, "filter", "");
        const size_t limit = static_cast<size_t>(std::clamp(extract_i32_or(args, "limit", 50), 1, 512));
        const auto files = target.mcp_list_fst(filter, limit);
        JsonArray arr;
        arr.reserve(files.size());
        for (const auto& f : files) arr.push_back(JsonValue::make_string(f));
        res["count"] = JsonValue::make_int(static_cast<int64_t>(arr.size()));
        res["files"] = JsonValue::make_array(std::move(arr));
        return JsonValue::make_object(std::move(res));
    }

    if (name == "runtime_diag") {
        const RuntimeDiagInfo diag = target.mcp_runtime_diag();
        const uint32_t free_bytes = (diag.free_arena_bytes != 0u)
            ? diag.free_arena_bytes
            : ((diag.arena_hi > diag.arena_lo) ? (diag.arena_hi - diag.arena_lo) : 0u);

        res["ok"] = JsonValue::make_bool(true);
        res["pc"] = JsonValue::make_string(format_hex32(diag.pc));
        res["frame_count"] = JsonValue::make_int(static_cast<int64_t>(diag.frame_count));
        res["insn_count"] = JsonValue::make_int(static_cast<int64_t>(diag.insn_count));
        res["active_thread_count"] = JsonValue::make_int(static_cast<int64_t>(diag.active_thread_count));

        JsonArray threads_arr;
        threads_arr.reserve(diag.threads.size());
        for (const auto& th : diag.threads) {
            JsonObject to;
            to["thread_va"] = JsonValue::make_string(format_hex32(th.thread_va));
            to["priority"] = JsonValue::make_int(static_cast<int64_t>(th.priority));
            to["state"] = JsonValue::make_string(th.state);
            to["pc"] = JsonValue::make_string(format_hex32(th.pc));
            to["stack_ptr"] = JsonValue::make_string(format_hex32(th.stack_ptr));
            threads_arr.push_back(JsonValue::make_object(std::move(to)));
        }
        res["threads"] = JsonValue::make_array(std::move(threads_arr));

        res["arena_lo"] = JsonValue::make_string(format_hex32(diag.arena_lo));
        res["arena_hi"] = JsonValue::make_string(format_hex32(diag.arena_hi));
        res["free_arena_bytes"] = JsonValue::make_int(static_cast<int64_t>(free_bytes));
        res["pending_dvd_callbacks"] = JsonValue::make_int(static_cast<int64_t>(diag.pending_dvd_callbacks));
        res["submitted_gx_draw_batches"] = JsonValue::make_int(static_cast<int64_t>(diag.submitted_gx_draw_batches));

        JsonObject vfx_obj;
        vfx_obj["mode_flags"] = JsonValue::make_string(format_hex32(diag.vfx_mode_flags));
        vfx_obj["slow_active"] = JsonValue::make_bool(diag.vfx_slow_active);
        vfx_obj["mach_speed_active"] = JsonValue::make_bool(diag.vfx_mach_speed_active);
        vfx_obj["zoom_active"] = JsonValue::make_bool(diag.vfx_zoom_active);
        res["vfx"] = JsonValue::make_object(std::move(vfx_obj));
        return JsonValue::make_object(std::move(res));
    }

    out_ok = false;
    res["error"] = JsonValue::make_string("Unknown tool or method: " + name);
    return JsonValue::make_object(std::move(res));
}

JsonValue make_rpc_result(const JsonValue& id, JsonValue result) {
    JsonObject resp;
    resp["jsonrpc"] = JsonValue::make_string("2.0");
    resp["id"] = id;
    resp["result"] = std::move(result);
    return JsonValue::make_object(std::move(resp));
}

JsonValue make_rpc_error(const JsonValue& id, int code, const std::string& msg) {
    JsonObject err;
    err["code"] = JsonValue::make_int(code);
    err["message"] = JsonValue::make_string(msg);
    JsonObject resp;
    resp["jsonrpc"] = JsonValue::make_string("2.0");
    resp["id"] = id;
    resp["error"] = JsonValue::make_object(std::move(err));
    return JsonValue::make_object(std::move(resp));
}

} // namespace

McpStdioServer::McpStdioServer(IMcpDebugTarget& target) : target_(target) {}

std::string McpStdioServer::handle_json_rpc_message(const std::string& request_json) {
    JsonValue req;
    JsonParser parser(request_json);
    if (!parser.parse(req) || !req.is_object()) {
        return json_serialize(make_rpc_error(JsonValue::make_null(), -32700, "Parse error"));
    }

    const JsonValue* id_ptr = req.find("id");
    const bool is_notification = (id_ptr == nullptr);
    const JsonValue id = id_ptr ? *id_ptr : JsonValue::make_null();

    const JsonValue* method_ptr = req.find("method");
    if (!method_ptr || !method_ptr->is_string()) {
        if (is_notification) return "";
        return json_serialize(make_rpc_error(id, -32600, "Invalid Request: missing method"));
    }
    const std::string& method = method_ptr->str_val;
    const JsonValue* params = req.find("params");

    if (method == "notifications/initialized" || method == "notifications/cancelled") {
        return "";
    }

    if (method == "initialize") {
        JsonObject caps;
        JsonObject tools_cap;
        tools_cap["listChanged"] = JsonValue::make_bool(false);
        caps["tools"] = JsonValue::make_object(std::move(tools_cap));

        JsonObject server_info;
        server_info["name"] = JsonValue::make_string("vj-winport-mcp");
        server_info["version"] = JsonValue::make_string("0.3.0");

        JsonObject result;
        result["protocolVersion"] = JsonValue::make_string("2025-03-26");
        result["capabilities"] = JsonValue::make_object(std::move(caps));
        result["serverInfo"] = JsonValue::make_object(std::move(server_info));
        return json_serialize(make_rpc_result(id, JsonValue::make_object(std::move(result))));
    }

    if (method == "ping") {
        return json_serialize(make_rpc_result(id, JsonValue::make_object()));
    }

    if (method == "tools/list") {
        return json_serialize(make_rpc_result(id, build_tools_list()));
    }

    if (method == "tools/call") {
        const std::string tool_name = extract_str_or(params, "name", "");
        if (tool_name.empty()) {
            return json_serialize(make_rpc_error(id, -32602, "tools/call requires params.name"));
        }
        const JsonValue* tool_args = params ? params->find("arguments") : nullptr;
        bool ok = true;
        JsonValue payload = execute_tool(target_, tool_name, tool_args, ok);

        JsonObject content_item;
        content_item["type"] = JsonValue::make_string("text");
        content_item["text"] = JsonValue::make_string(json_serialize(payload));

        JsonArray content;
        content.push_back(JsonValue::make_object(std::move(content_item)));

        JsonObject call_result;
        call_result["content"] = JsonValue::make_array(std::move(content));
        call_result["structuredContent"] = std::move(payload);
        call_result["isError"] = JsonValue::make_bool(!ok);
        return json_serialize(make_rpc_result(id, JsonValue::make_object(std::move(call_result))));
    }

    // Direct JSON-RPC method dispatch for lightweight CLI/CI scripts
    bool ok = true;
    JsonValue payload = execute_tool(target_, method, params, ok);
    if (is_notification) return "";
    if (!ok && payload.find("error") != nullptr && payload.find("ok") == nullptr) {
        return json_serialize(make_rpc_error(id, -32601, extract_str_or(&payload, "error", "Method not found")));
    }
    return json_serialize(make_rpc_result(id, std::move(payload)));
}

int McpStdioServer::run_stdio(std::istream& in, std::ostream& out) {
    std::string line;
    while (std::getline(in, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) {
            line.pop_back();
        }
        if (line.empty()) continue;

        bool use_content_length = false;
        std::string payload;

        // Detect Content-Length LSP/MCP framing (case-insensitive prefix)
        std::string lower_prefix = line.substr(0, std::min<size_t>(line.size(), 15));
        for (char& c : lower_prefix) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

        if (lower_prefix == "content-length:") {
            use_content_length = true;
            size_t content_len = static_cast<size_t>(std::strtoull(line.c_str() + 15, nullptr, 10));
            // Consume remaining headers until empty line
            while (std::getline(in, line)) {
                while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) {
                    line.pop_back();
                }
                if (line.empty()) break;
            }
            if (content_len == 0 || content_len > (16u * 1024u * 1024u)) {
                continue;
            }
            payload.resize(content_len);
            in.read(payload.data(), static_cast<std::streamsize>(content_len));
            if (static_cast<size_t>(in.gcount()) != content_len) {
                break;
            }
        } else {
            payload = line;
        }

        const std::string reply = handle_json_rpc_message(payload);
        if (reply.empty()) continue;

        if (use_content_length) {
            out << "Content-Length: " << reply.size() << "\r\n\r\n" << reply;
        } else {
            out << reply << '\n';
        }
        out.flush();
    }
    return 0;
}

} // namespace vj::mcp
