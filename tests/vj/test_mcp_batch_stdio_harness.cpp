#include "../../src/runtime/vj_mcp_batch_stdio_harness.hpp"

#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check((expr), #expr)

} // namespace

int main() {
    using namespace vj::mcp;

    VjMcpBatchStdioHarness harness(4096u);

    // 1. Split-byte Content-Length parsing (1 byte at a time)
    const std::string body1 = "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\"}";
    const std::string wire1 = "Content-Length: " + std::to_string(body1.size()) + "\r\n\r\n" + body1;

    std::vector<StdioFramedMessage> got1;
    for (size_t i = 0u; i < wire1.size(); ++i) {
        auto chunk_msgs = harness.feed_chunk(std::string_view(wire1.data() + i, 1u));
        for (auto& m : chunk_msgs) {
            got1.push_back(std::move(m));
        }
    }
    VJ_CHECK(got1.size() == 1u);
    VJ_CHECK(got1[0].mode == StdioFrameMode::ContentLength);
    VJ_CHECK(got1[0].raw_payload == body1);
    VJ_CHECK(!got1[0].is_batch);
    VJ_CHECK(harness.buffered_bytes() == 0u);

    // 2. NDJSON fallback with CRLF & LF, pipelined in one chunk
    const std::string nd1 = "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"a\"}";
    const std::string nd2 = "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"b\"}";
    auto got2 = harness.feed_chunk(nd1 + "\r\n" + nd2 + "\n");
    VJ_CHECK(got2.size() == 2u);
    VJ_CHECK(got2[0].mode == StdioFrameMode::NdJson);
    VJ_CHECK(got2[0].raw_payload == nd1);
    VJ_CHECK(got2[1].mode == StdioFrameMode::NdJson);
    VJ_CHECK(got2[1].raw_payload == nd2);

    // 3. Malformed header recovery followed by valid Content-Length frame
    const std::string body3 = "{\"jsonrpc\":\"2.0\",\"id\":4,\"method\":\"ok\"}";
    const std::string bad_and_good =
        "Content-Length: not_a_number\r\n\r\n"
        "X-Custom-Only: 123\r\n\r\n"
        "garbage_line_no_colon\n"
        "content-length: " + std::to_string(body3.size()) + "\r\n"
        "Content-Type: application/vscode-jsonrpc; charset=utf-8\r\n\r\n"
        + body3;
    auto got3 = harness.feed_chunk(bad_and_good);
    VJ_CHECK(got3.size() == 1u);
    VJ_CHECK(got3[0].mode == StdioFrameMode::ContentLength);
    VJ_CHECK(got3[0].raw_payload == body3);
    VJ_CHECK(harness.stats().malformed_headers_recovered == 3ull);

    // Oversized Content-Length (> 4096) triggers recovery cleanly
    const std::string oversized = "Content-Length: 999999\r\n\r\n";
    auto got_ov = harness.feed_chunk(oversized);
    VJ_CHECK(got_ov.empty());
    VJ_CHECK(harness.stats().malformed_headers_recovered == 4ull);

    // 4. JSON-RPC 2.0 batch array splitting & strict ordering preservation
    const std::string batch_payload =
        "[{\"jsonrpc\":\"2.0\",\"id\":10,\"method\":\"first\",\"params\":{\"s\":\"a,b]c\"}},"
        "{\"jsonrpc\":\"2.0\",\"method\":\"notify_only\"},"
        "{\"jsonrpc\":\"2.0\",\"id\":11,\"method\":\"third\"}]";
    const std::string batch_wire = VjMcpBatchStdioHarness::encode_frame(
        batch_payload, StdioFrameMode::ContentLength
    );

    std::vector<std::string> seen_order;
    auto handler = [&seen_order](std::string_view req) -> std::string {
        seen_order.emplace_back(req);
        if (req.find("notify_only") != std::string_view::npos) {
            return ""; // Notifications produce no response
        }
        if (req.find("\"id\":10") != std::string_view::npos) {
            return "{\"jsonrpc\":\"2.0\",\"id\":10,\"result\":\"R1\"}";
        }
        return "{\"jsonrpc\":\"2.0\",\"id\":11,\"result\":\"R3\"}";
    };

    auto resps = harness.feed_and_dispatch(batch_wire, handler);
    VJ_CHECK(seen_order.size() == 3u);
    VJ_CHECK(seen_order[0].find("\"id\":10") != std::string::npos);
    VJ_CHECK(seen_order[1].find("notify_only") != std::string::npos);
    VJ_CHECK(seen_order[2].find("\"id\":11") != std::string::npos);
    VJ_CHECK(resps.size() == 1u);
    VJ_CHECK(resps[0].find("Content-Length: ") == 0u);
    const size_t r1_pos = resps[0].find("\"result\":\"R1\"");
    const size_t r3_pos = resps[0].find("\"result\":\"R3\"");
    VJ_CHECK(r1_pos != std::string::npos);
    VJ_CHECK(r3_pos != std::string::npos);
    VJ_CHECK(r1_pos < r3_pos);

    // 5. Empty batch array returns JSON-RPC 2.0 Invalid Request (-32600)
    auto empty_batch_resps = harness.feed_and_dispatch("[]\n", handler);
    VJ_CHECK(empty_batch_resps.size() == 1u);
    VJ_CHECK(empty_batch_resps[0].find("-32600") != std::string::npos);
    VJ_CHECK(empty_batch_resps[0].back() == '\n');

    // 6. Stats summary & reset
    const auto st = harness.stats();
    VJ_CHECK(st.frames_decoded == 6ull);
    VJ_CHECK(st.content_length_frames == 3ull);
    VJ_CHECK(st.ndjson_frames == 3ull);
    VJ_CHECK(st.batch_frames == 2ull);

    harness.reset();
    VJ_CHECK(harness.stats().frames_decoded == 0ull);

    std::cout << "VjMcpBatchStdioHarness tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
