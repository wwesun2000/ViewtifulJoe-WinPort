#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Unified PowerPC Execution & Diagnostics Bridge
// Orchestrates VjPpcBlockCache, PPC Disassembly Context Snapshots,
// VjPerfTelemetry Per-Frame Samples, and VjCrashDumpHandler Sanitized Dumps.
// Standalone C++20, zero <windows.h> dependency in header.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "vj_crash_dump_handler.hpp"
#include "vj_perf_telemetry.hpp"
#include "vj_ppc_block_cache.hpp"
#include "vj_ppc_disasm.hpp"

namespace vj::runtime {

struct PpcExecBridgeConfig {
    size_t block_cache_capacity = VjPpcBlockCache::kDefaultCapacity;
    uint32_t max_block_insns = VjPpcBlockCache::kDefaultMaxBlockInsns;
    uint32_t disasm_words_before = 4u;
    uint32_t disasm_words_after = 4u;

    std::string gpu_backend = "Unknown";
    std::string aspect_mode = "16:9";
    std::string game_id = "GVFJ08";
    uint8_t game_revision = 0u;
    std::string build_tag = "vj-recomp-dev";

    std::string crash_output_dir = "logs";
    bool auto_write_crash_file = false;
};

struct PpcBlockLookupResult {
    const DecodedBasicBlock* block = nullptr;
    bool cache_hit = false;
    bool halted_to_zero = false;
    uint32_t requested_pc = 0u;
    uint32_t insn_count = 0u;
};

struct PpcDisasmSnapshot {
    uint32_t pc = 0u;
    uint32_t lr = 0u;
    std::vector<DecodedPpcInsn> insns;
    std::string formatted_trace;
};

struct PpcHaltSynthesisResult {
    bool synthesized = false;
    bool halted_to_zero = false;
    bool wrote_file = false;
    std::string output_file_path;
    std::string file_error;
    CrashReportContext crash_context{};
    std::string disasm_trace;
    std::string sanitized_report;
};

struct PpcExecBridgeStats {
    BlockCacheStats block_cache{};
    PerfTelemetrySummary telemetry{};
    uint64_t lookup_requests = 0ull;
    uint64_t zero_pc_halts = 0ull;
    uint64_t crash_dumps_synthesized = 0ull;
    uint64_t frames_pushed = 0ull;
};

class VjPpcExecBridge {
public:
    static constexpr uint32_t kGuestHaltedToZeroFaultCode = 0xE0000001u;
    static constexpr uint32_t kGuestRuntimeHaltFaultCode = 0xE0000002u;

    explicit VjPpcExecBridge(const PpcExecBridgeConfig& config = PpcExecBridgeConfig{});
    ~VjPpcExecBridge() = default;

    VjPpcExecBridge(const VjPpcExecBridge&) = delete;
    VjPpcExecBridge& operator=(const VjPpcExecBridge&) = delete;

    // Resets block cache, telemetry ring, recent PC trace ring, and bridge counters.
    void reset() noexcept;

    // Updates runtime metadata mirrored into synthesized crash dumps.
    void update_runtime_metadata(
        std::string_view gpu_backend,
        std::string_view aspect_mode,
        std::string_view game_id,
        uint8_t game_revision,
        std::string_view build_tag
    );

    void set_crash_output_directory(std::string_view dir_path);
    void set_auto_write_crash_file(bool enabled) noexcept;
    void set_disasm_window(uint32_t words_before, uint32_t words_after) noexcept;

    // Records guest PC into the crash trace ring and performs a block-cache lookup or decode.
    // Flags `halted_to_zero` without touching memory when `pc == 0u`.
    [[nodiscard]] PpcBlockLookupResult lookup_or_decode_block(
        uint32_t pc,
        const VjPpcBlockCache::ReadWordFn& read_word
    );

    // Fast-path cached lookup without decoding on miss.
    [[nodiscard]] const DecodedBasicBlock* find_cached_block(uint32_t pc) noexcept;

    // Invalidates cached basic blocks overlapping [addr, addr + byte_len).
    size_t invalidate_code_range(uint32_t addr, uint32_t byte_len) noexcept;

    // Clears all cached basic blocks.
    void invalidate_all_blocks() noexcept;

    // Captures a disassembly context snapshot around opts.pc (or opts.lr when pc == 0).
    [[nodiscard]] PpcDisasmSnapshot capture_disasm_snapshot(
        const CrashTraceContextOptions& opts,
        const ReadBe32Fn& read_be32
    ) const;

    // Looks up or decodes a basic block at start_pc and disassembles every instruction in it.
    [[nodiscard]] PpcDisasmSnapshot capture_block_disasm(
        uint32_t start_pc,
        const ReadBe32Fn& read_be32
    );

    // Pushes a per-frame telemetry sample into VjPerfTelemetry.
    void push_frame_sample(const PerfFrameSample& sample) noexcept;

    // Convenience helper constructing and pushing a PerfFrameSample.
    void push_frame_metrics(
        uint64_t frame_index,
        double frame_duration_ms,
        uint64_t ppc_insns,
        uint32_t gx_draw_calls = 0u,
        uint32_t gx_triangles = 0u,
        uint32_t dvd_reads = 0u,
        uint64_t dvd_bytes_read = 0ull,
        uint32_t active_ax_voices = 0u
    ) noexcept;

    [[nodiscard]] PerfTelemetrySummary summarize_telemetry() const;
    [[nodiscard]] std::string format_telemetry_json() const;

    // Handles a halted-to-zero PC (or explicit guest halt) by capturing a disassembly snapshot,
    // building a sanitized CrashReportContext, formatting the diagnostic report, and optionally
    // writing it to disk.
    [[nodiscard]] PpcHaltSynthesisResult handle_halted_to_zero(
        const GuestPpcCrashState& guest_state,
        const ReadBe32Fn& read_be32,
        std::string_view note = {},
        const std::vector<uint32_t>& callstack_lrs = {},
        std::string_view explicit_output_path = {}
    );

    // General sanitized crash dump synthesis with explicit native fault details.
    [[nodiscard]] PpcHaltSynthesisResult synthesize_crash_dump(
        const GuestPpcCrashState& guest_state,
        uint32_t fault_code,
        uint64_t native_fault_ip,
        uint64_t native_fault_addr,
        bool is_write_violation,
        const ReadBe32Fn& read_be32,
        std::string_view note = {},
        const std::vector<uint32_t>& callstack_lrs = {},
        std::string_view explicit_output_path = {}
    );

    [[nodiscard]] PpcExecBridgeStats stats() const;

    [[nodiscard]] const VjPpcBlockCache& block_cache() const noexcept { return block_cache_; }
    [[nodiscard]] VjPpcBlockCache& block_cache() noexcept { return block_cache_; }

    [[nodiscard]] const VjPerfTelemetry& telemetry() const noexcept { return telemetry_; }
    [[nodiscard]] VjPerfTelemetry& telemetry() noexcept { return telemetry_; }

    [[nodiscard]] const VjCrashDumpHandler& crash_handler() const noexcept { return crash_handler_; }
    [[nodiscard]] VjCrashDumpHandler& crash_handler() noexcept { return crash_handler_; }

private:
    [[nodiscard]] std::string build_default_crash_file_path(uint32_t frame_count) const;

    VjPpcBlockCache block_cache_;
    VjPerfTelemetry telemetry_{};
    VjCrashDumpHandler crash_handler_{};

    uint32_t disasm_words_before_ = 4u;
    uint32_t disasm_words_after_ = 4u;
    std::string crash_output_dir_ = "logs";
    bool auto_write_crash_file_ = false;

    uint64_t lookup_requests_ = 0ull;
    uint64_t zero_pc_halts_ = 0ull;
    uint64_t crash_dumps_synthesized_ = 0ull;
    uint64_t frames_pushed_ = 0ull;
};

} // namespace vj::runtime
