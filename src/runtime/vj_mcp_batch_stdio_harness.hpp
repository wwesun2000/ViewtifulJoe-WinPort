#pragma once

// ============================================================================
// Viewtiful Joe WinPort — MCP Pipelined Stdio JSON-RPC 2.0 Content-Length / NDJSON Framer
// Standalone C++20, zero external JSON deps, zero Win32 header dependency.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace vj::mcp {

enum class StdioFrameMode : uint8_t {
    ContentLength = 0u,
    NdJson        = 1u
};

struct StdioFramedMessage {
    StdioFrameMode           mode        = StdioFrameMode::ContentLength;
    std::string              raw_payload;
    bool                     is_batch    = false;
    std::vector<std::string> batch_elements;
};

struct StdioHarnessStats {
    uint64_t frames_decoded              = 0ull;
    uint64_t content_length_frames       = 0ull;
    uint64_t ndjson_frames               = 0ull;
    uint64_t batch_frames                = 0ull;
    uint64_t malformed_headers_recovered = 0ull;
    size_t   buffered_bytes              = 0u;
};

using StdioRpcHandler = std::function<std::string(std::string_view request_json)>;

class VjMcpBatchStdioHarness {
public:
    static constexpr size_t kDefaultMaxPayloadBytes = 4u * 1024u * 1024u; // 4 MiB
    static constexpr size_t kMaxHeaderBlockBytes    = 8192u;

    explicit VjMcpBatchStdioHarness(size_t max_payload_bytes = kDefaultMaxPayloadBytes);

    void reset() noexcept;

    // Feeds an arbitrary byte chunk (including 1-byte splits) and extracts all complete frames.
    [[nodiscard]] std::vector<StdioFramedMessage> feed_chunk(std::string_view chunk);

    // Feeds a chunk and dispatches every complete message through `handler`, returning framed responses.
    [[nodiscard]] std::vector<std::string> feed_and_dispatch(
        std::string_view chunk,
        const StdioRpcHandler& handler
    );

    // Dispatches a single already-framed message (single object or JSON-RPC 2.0 batch array).
    [[nodiscard]] static std::string dispatch_message(
        const StdioFramedMessage& msg,
        const StdioRpcHandler& handler
    );

    // Encodes a response payload using LSP Content-Length or NDJSON framing.
    [[nodiscard]] static std::string encode_frame(
        std::string_view payload,
        StdioFrameMode mode
    );

    // Splits a top-level JSON array "[{...},{...}]" into ordered element substrings.
    [[nodiscard]] static bool split_json_batch_array(
        std::string_view payload,
        std::vector<std::string>& out_elements
    );

    [[nodiscard]] StdioHarnessStats stats() const noexcept;
    [[nodiscard]] size_t buffered_bytes() const noexcept { return buffer_.size(); }

private:
    static std::string_view trim_ascii(std::string_view sv) noexcept;
    static bool iequals_prefix(std::string_view text, std::string_view prefix) noexcept;
    bool parse_content_length_header(
        std::string_view header_block,
        size_t& out_content_length
    ) const noexcept;
    void finalize_message(
        StdioFrameMode mode,
        std::string payload,
        std::vector<StdioFramedMessage>& out_msgs
    );

    size_t      max_payload_bytes_           = kDefaultMaxPayloadBytes;
    std::string buffer_;
    uint64_t    frames_decoded_              = 0ull;
    uint64_t    content_length_frames_       = 0ull;
    uint64_t    ndjson_frames_               = 0ull;
    uint64_t    batch_frames_                = 0ull;
    uint64_t    malformed_headers_recovered_ = 0ull;
};

} // namespace vj::mcp
