#include "vj_mcp_batch_stdio_harness.hpp"

#include <cctype>
#include <charconv>

namespace vj::mcp {

VjMcpBatchStdioHarness::VjMcpBatchStdioHarness(size_t max_payload_bytes)
    : max_payload_bytes_(max_payload_bytes > 0u ? max_payload_bytes : 1u) {}

void VjMcpBatchStdioHarness::reset() noexcept {
    buffer_.clear();
    frames_decoded_              = 0ull;
    content_length_frames_       = 0ull;
    ndjson_frames_               = 0ull;
    batch_frames_                = 0ull;
    malformed_headers_recovered_ = 0ull;
}

std::vector<StdioFramedMessage> VjMcpBatchStdioHarness::feed_chunk(std::string_view chunk) {
    std::vector<StdioFramedMessage> results;
    if (!chunk.empty()) {
        buffer_.append(chunk.data(), chunk.size());
    }

    while (!buffer_.empty()) {
        // Skip leading whitespace / blank lines
        size_t first_non_ws = 0u;
        while (first_non_ws < buffer_.size()) {
            const char ch = buffer_[first_non_ws];
            if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') {
                ++first_non_ws;
            } else {
                break;
            }
        }
        if (first_non_ws > 0u) {
            buffer_.erase(0u, first_non_ws);
        }
        if (buffer_.empty()) {
            break;
        }

        const char lead = buffer_[0u];

        // Case 1: Newline-delimited JSON (starts with '{' or '[')
        if (lead == '{' || lead == '[') {
            const size_t nl_pos = buffer_.find('\n');
            if (nl_pos == std::string::npos) {
                break;
            }
            std::string line = buffer_.substr(0u, nl_pos);
            buffer_.erase(0u, nl_pos + 1u);
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            const std::string_view trimmed = trim_ascii(line);
            if (!trimmed.empty() && trimmed.size() <= max_payload_bytes_) {
                finalize_message(StdioFrameMode::NdJson, std::string(trimmed), results);
            } else {
                malformed_headers_recovered_ += 1ull;
            }
            continue;
        }

        // Case 2: Check whether the first complete line is a valid header line (must contain ':').
        const size_t first_nl = buffer_.find('\n');
        if (first_nl != std::string::npos) {
            const std::string_view first_line = trim_ascii(std::string_view(buffer_).substr(0u, first_nl));
            if (first_line.find(':') == std::string_view::npos) {
                buffer_.erase(0u, first_nl + 1u);
                malformed_headers_recovered_ += 1ull;
                continue;
            }
        }

        // Case 3: LSP-style Header Block ("Content-Length: N\r\n\r\n" or "\n\n")
        const size_t crlf_sep = buffer_.find("\r\n\r\n");
        const size_t lf_sep   = buffer_.find("\n\n");
        size_t sep_pos        = std::string::npos;
        size_t sep_len        = 0u;

        if (crlf_sep != std::string::npos && (lf_sep == std::string::npos || crlf_sep < lf_sep)) {
            sep_pos = crlf_sep;
            sep_len = 4u;
        } else if (lf_sep != std::string::npos) {
            sep_pos = lf_sep;
            sep_len = 2u;
        }

        if (sep_pos == std::string::npos) {
            if (buffer_.size() > kMaxHeaderBlockBytes) {
                buffer_.clear();
                malformed_headers_recovered_ += 1ull;
            }
            break;
        }

        const std::string_view header_block(buffer_.data(), sep_pos);
        size_t content_length = 0u;
        if (!parse_content_length_header(header_block, content_length)) {
            buffer_.erase(0u, sep_pos + sep_len);
            malformed_headers_recovered_ += 1ull;
            continue;
        }

        const size_t body_offset = sep_pos + sep_len;
        if (buffer_.size() < body_offset + content_length) {
            break;
        }

        std::string payload = buffer_.substr(body_offset, content_length);
        buffer_.erase(0u, body_offset + content_length);
        finalize_message(StdioFrameMode::ContentLength, std::move(payload), results);
    }

    return results;
}

std::vector<std::string> VjMcpBatchStdioHarness::feed_and_dispatch(
    std::string_view chunk,
    const StdioRpcHandler& handler
) {
    std::vector<std::string> responses;
    const std::vector<StdioFramedMessage> msgs = feed_chunk(chunk);
    for (const auto& msg : msgs) {
        std::string framed = dispatch_message(msg, handler);
        if (!framed.empty()) {
            responses.push_back(std::move(framed));
        }
    }
    return responses;
}

std::string VjMcpBatchStdioHarness::dispatch_message(
    const StdioFramedMessage& msg,
    const StdioRpcHandler& handler
) {
    if (!handler) {
        return {};
    }

    if (!msg.is_batch) {
        const std::string resp = handler(msg.raw_payload);
        if (resp.empty()) {
            return {};
        }
        return encode_frame(resp, msg.mode);
    }

    if (msg.batch_elements.empty()) {
        const std::string err_json =
            "{\"jsonrpc\":\"2.0\",\"id\":null,\"error\":{\"code\":-32600,\"message\":\"Invalid Request\"}}";
        return encode_frame(err_json, msg.mode);
    }

    std::vector<std::string> batch_resps;
    batch_resps.reserve(msg.batch_elements.size());
    for (const auto& elem : msg.batch_elements) {
        std::string r = handler(elem);
        if (!r.empty()) {
            batch_resps.push_back(std::move(r));
        }
    }

    if (batch_resps.empty()) {
        return {};
    }

    std::string combined = "[";
    for (size_t i = 0u; i < batch_resps.size(); ++i) {
        if (i > 0u) {
            combined += ",";
        }
        combined += batch_resps[i];
    }
    combined += "]";
    return encode_frame(combined, msg.mode);
}

std::string VjMcpBatchStdioHarness::encode_frame(
    std::string_view payload,
    StdioFrameMode mode
) {
    if (mode == StdioFrameMode::NdJson) {
        std::string out;
        out.reserve(payload.size() + 1u);
        out.append(payload.data(), payload.size());
        out.push_back('\n');
        return out;
    }
    std::string out = "Content-Length: " + std::to_string(payload.size()) + "\r\n\r\n";
    out.append(payload.data(), payload.size());
    return out;
}

bool VjMcpBatchStdioHarness::split_json_batch_array(
    std::string_view payload,
    std::vector<std::string>& out_elements
) {
    out_elements.clear();
    const std::string_view trimmed = trim_ascii(payload);
    if (trimmed.size() < 2u || trimmed.front() != '[' || trimmed.back() != ']') {
        return false;
    }

    const std::string_view inner = trim_ascii(trimmed.substr(1u, trimmed.size() - 2u));
    if (inner.empty()) {
        return true;
    }

    int  brace_depth   = 0;
    int  bracket_depth = 0;
    bool in_string     = false;
    bool escaped       = false;
    size_t elem_start  = 0u;

    for (size_t i = 0u; i < inner.size(); ++i) {
        const char ch = inner[i];
        if (in_string) {
            if (escaped) {
                escaped = false;
            } else if (ch == '\\') {
                escaped = true;
            } else if (ch == '"') {
                in_string = false;
            }
            continue;
        }
        if (ch == '"') {
            in_string = true;
        } else if (ch == '{') {
            ++brace_depth;
        } else if (ch == '}') {
            --brace_depth;
            if (brace_depth < 0) return false;
        } else if (ch == '[') {
            ++bracket_depth;
        } else if (ch == ']') {
            --bracket_depth;
            if (bracket_depth < 0) return false;
        } else if (ch == ',' && brace_depth == 0 && bracket_depth == 0) {
            const std::string_view part = trim_ascii(inner.substr(elem_start, i - elem_start));
            if (part.empty()) {
                return false;
            }
            out_elements.emplace_back(part);
            elem_start = i + 1u;
        }
    }

    if (in_string || brace_depth != 0 || bracket_depth != 0) {
        out_elements.clear();
        return false;
    }

    const std::string_view last_part = trim_ascii(inner.substr(elem_start));
    if (last_part.empty()) {
        out_elements.clear();
        return false;
    }
    out_elements.emplace_back(last_part);
    return true;
}

StdioHarnessStats VjMcpBatchStdioHarness::stats() const noexcept {
    StdioHarnessStats s{};
    s.frames_decoded              = frames_decoded_;
    s.content_length_frames       = content_length_frames_;
    s.ndjson_frames               = ndjson_frames_;
    s.batch_frames                = batch_frames_;
    s.malformed_headers_recovered = malformed_headers_recovered_;
    s.buffered_bytes              = buffer_.size();
    return s;
}

std::string_view VjMcpBatchStdioHarness::trim_ascii(std::string_view sv) noexcept {
    size_t start = 0u;
    while (start < sv.size() && (sv[start] == ' ' || sv[start] == '\t' || sv[start] == '\r' || sv[start] == '\n')) {
        ++start;
    }
    size_t end = sv.size();
    while (end > start && (sv[end - 1u] == ' ' || sv[end - 1u] == '\t' || sv[end - 1u] == '\r' || sv[end - 1u] == '\n')) {
        --end;
    }
    return sv.substr(start, end - start);
}

bool VjMcpBatchStdioHarness::iequals_prefix(
    std::string_view text,
    std::string_view prefix
) noexcept {
    if (text.size() < prefix.size()) {
        return false;
    }
    for (size_t i = 0u; i < prefix.size(); ++i) {
        const unsigned char a = static_cast<unsigned char>(text[i]);
        const unsigned char b = static_cast<unsigned char>(prefix[i]);
        if (std::tolower(a) != std::tolower(b)) {
            return false;
        }
    }
    return true;
}

bool VjMcpBatchStdioHarness::parse_content_length_header(
    std::string_view header_block,
    size_t& out_content_length
) const noexcept {
    out_content_length = 0u;
    bool found = false;
    size_t pos = 0u;

    while (pos <= header_block.size()) {
        const size_t nl = header_block.find('\n', pos);
        const std::string_view line = trim_ascii(
            (nl == std::string_view::npos)
                ? header_block.substr(pos)
                : header_block.substr(pos, nl - pos)
        );
        if (iequals_prefix(line, "content-length:")) {
            const std::string_view val_sv = trim_ascii(line.substr(15u));
            if (val_sv.empty()) {
                return false;
            }
            size_t parsed = 0u;
            const auto res = std::from_chars(val_sv.data(), val_sv.data() + val_sv.size(), parsed);
            if (res.ec != std::errc{} || res.ptr != (val_sv.data() + val_sv.size())) {
                return false;
            }
            if (parsed == 0u || parsed > max_payload_bytes_) {
                return false;
            }
            out_content_length = parsed;
            found = true;
        }
        if (nl == std::string_view::npos) {
            break;
        }
        pos = nl + 1u;
    }

    return found;
}

void VjMcpBatchStdioHarness::finalize_message(
    StdioFrameMode mode,
    std::string payload,
    std::vector<StdioFramedMessage>& out_msgs
) {
    StdioFramedMessage msg{};
    msg.mode        = mode;
    msg.raw_payload = std::move(payload);

    const std::string_view trimmed = trim_ascii(msg.raw_payload);
    if (!trimmed.empty() && trimmed.front() == '[') {
        std::vector<std::string> elems;
        if (split_json_batch_array(trimmed, elems)) {
            msg.is_batch       = true;
            msg.batch_elements = std::move(elems);
            batch_frames_ += 1ull;
        }
    }

    frames_decoded_ += 1ull;
    if (mode == StdioFrameMode::ContentLength) {
        content_length_frames_ += 1ull;
    } else {
        ndjson_frames_ += 1ull;
    }
    out_msgs.push_back(std::move(msg));
}

} // namespace vj::mcp
