#include "vj_ppc_exec_bridge.hpp"

#include <cstdio>
#include <filesystem>
#include <system_error>

namespace vj::runtime {

namespace {

uint32_t align_down_4(uint32_t addr) noexcept {
    return addr & ~3u;
}

} // namespace

VjPpcExecBridge::VjPpcExecBridge(const PpcExecBridgeConfig& config)
    : block_cache_(config.block_cache_capacity, config.max_block_insns),
      disasm_words_before_(config.disasm_words_before),
      disasm_words_after_(config.disasm_words_after),
      crash_output_dir_(config.crash_output_dir.empty() ? std::string("logs") : config.crash_output_dir),
      auto_write_crash_file_(config.auto_write_crash_file) {
    crash_handler_.set_runtime_metadata(
        config.gpu_backend,
        config.aspect_mode,
        config.game_id,
        config.game_revision,
        config.build_tag
    );
    crash_handler_.set_crash_output_directory(crash_output_dir_);
}

void VjPpcExecBridge::reset() noexcept {
    block_cache_.invalidate_all();
    block_cache_.reset_stats();
    telemetry_.reset();
    crash_handler_.clear_pc_ring();
    lookup_requests_ = 0ull;
    zero_pc_halts_ = 0ull;
    crash_dumps_synthesized_ = 0ull;
    frames_pushed_ = 0ull;
}

void VjPpcExecBridge::update_runtime_metadata(
    std::string_view gpu_backend,
    std::string_view aspect_mode,
    std::string_view game_id,
    uint8_t game_revision,
    std::string_view build_tag
) {
    crash_handler_.set_runtime_metadata(
        gpu_backend,
        aspect_mode,
        game_id,
        game_revision,
        build_tag
    );
}

void VjPpcExecBridge::set_crash_output_directory(std::string_view dir_path) {
    crash_output_dir_ = dir_path.empty() ? std::string("logs") : std::string(dir_path);
    crash_handler_.set_crash_output_directory(crash_output_dir_);
}

void VjPpcExecBridge::set_auto_write_crash_file(bool enabled) noexcept {
    auto_write_crash_file_ = enabled;
}

void VjPpcExecBridge::set_disasm_window(uint32_t words_before, uint32_t words_after) noexcept {
    disasm_words_before_ = words_before;
    disasm_words_after_ = words_after;
}

PpcBlockLookupResult VjPpcExecBridge::lookup_or_decode_block(
    uint32_t pc,
    const VjPpcBlockCache::ReadWordFn& read_word
) {
    ++lookup_requests_;
    crash_handler_.record_guest_pc(pc);

    PpcBlockLookupResult result{};
    result.requested_pc = pc;

    if (pc == 0u) {
        ++zero_pc_halts_;
        result.halted_to_zero = true;
        return result;
    }

    const uint64_t hits_before = block_cache_.stats().hits;
    const DecodedBasicBlock* decoded = block_cache_.get_or_decode(pc, read_word);
    const uint64_t hits_after = block_cache_.stats().hits;

    result.block = decoded;
    result.cache_hit = (decoded != nullptr) && (hits_after > hits_before);
    result.insn_count = (decoded != nullptr) ? static_cast<uint32_t>(decoded->insns.size()) : 0u;
    return result;
}

const DecodedBasicBlock* VjPpcExecBridge::find_cached_block(uint32_t pc) noexcept {
    return block_cache_.find_cached(pc);
}

size_t VjPpcExecBridge::invalidate_code_range(uint32_t addr, uint32_t byte_len) noexcept {
    return block_cache_.invalidate_range(addr, byte_len);
}

void VjPpcExecBridge::invalidate_all_blocks() noexcept {
    block_cache_.invalidate_all();
}

PpcDisasmSnapshot VjPpcExecBridge::capture_disasm_snapshot(
    const CrashTraceContextOptions& opts,
    const ReadBe32Fn& read_be32
) const {
    PpcDisasmSnapshot snapshot{};
    snapshot.pc = opts.pc;
    snapshot.lr = opts.lr;
    snapshot.formatted_trace = format_crash_trace_context(opts, read_be32);

    if (!read_be32) {
        return snapshot;
    }

    const uint32_t anchor = (opts.pc != 0u) ? align_down_4(opts.pc) : align_down_4(opts.lr);
    if (anchor == 0u) {
        return snapshot;
    }

    const uint32_t before_bytes = opts.words_before * 4u;
    const uint32_t start_addr = (anchor >= before_bytes) ? (anchor - before_bytes) : 0u;
    const uint64_t total_words =
        static_cast<uint64_t>(opts.words_before) + 1ull + static_cast<uint64_t>(opts.words_after);

    snapshot.insns.reserve(static_cast<size_t>(total_words));
    for (uint64_t idx = 0ull; idx < total_words; ++idx) {
        const uint64_t addr64 = static_cast<uint64_t>(start_addr) + (idx * 4ull);
        if (addr64 > 0xFFFFFFFCull) {
            break;
        }
        const uint32_t addr = static_cast<uint32_t>(addr64);
        uint32_t word = 0u;
        if (read_be32(addr, word)) {
            snapshot.insns.push_back(decode_ppc_insn(addr, word));
        }
    }

    return snapshot;
}

PpcDisasmSnapshot VjPpcExecBridge::capture_block_disasm(
    uint32_t start_pc,
    const ReadBe32Fn& read_be32
) {
    PpcDisasmSnapshot snapshot{};
    snapshot.pc = start_pc;

    CrashTraceContextOptions opts{};
    opts.pc = start_pc;
    opts.words_before = disasm_words_before_;
    opts.words_after = disasm_words_after_;
    snapshot.formatted_trace = format_crash_trace_context(opts, read_be32);

    if (start_pc == 0u || !read_be32) {
        return snapshot;
    }

    const PpcBlockLookupResult lookup = lookup_or_decode_block(start_pc, read_be32);
    if (lookup.block == nullptr) {
        return snapshot;
    }

    snapshot.insns.reserve(lookup.block->insns.size());
    for (const PredecodedInsn& pre : lookup.block->insns) {
        snapshot.insns.push_back(decode_ppc_insn(pre.pc, pre.raw_word));
    }
    return snapshot;
}

void VjPpcExecBridge::push_frame_sample(const PerfFrameSample& sample) noexcept {
    telemetry_.record_frame(sample);
    ++frames_pushed_;
}

void VjPpcExecBridge::push_frame_metrics(
    uint64_t frame_index,
    double frame_duration_ms,
    uint64_t ppc_insns,
    uint32_t gx_draw_calls,
    uint32_t gx_triangles,
    uint32_t dvd_reads,
    uint64_t dvd_bytes_read,
    uint32_t active_ax_voices
) noexcept {
    PerfFrameSample sample{};
    sample.frame_index = frame_index;
    sample.frame_duration_ms = frame_duration_ms;
    sample.ppc_insns = ppc_insns;
    sample.gx_draw_calls = gx_draw_calls;
    sample.gx_triangles = gx_triangles;
    sample.dvd_reads = dvd_reads;
    sample.dvd_bytes_read = dvd_bytes_read;
    sample.active_ax_voices = active_ax_voices;
    push_frame_sample(sample);
}

PerfTelemetrySummary VjPpcExecBridge::summarize_telemetry() const {
    return telemetry_.summarize();
}

std::string VjPpcExecBridge::format_telemetry_json() const {
    return VjPerfTelemetry::format_summary_json(telemetry_.summarize());
}

PpcHaltSynthesisResult VjPpcExecBridge::handle_halted_to_zero(
    const GuestPpcCrashState& guest_state,
    const ReadBe32Fn& read_be32,
    std::string_view note,
    const std::vector<uint32_t>& callstack_lrs,
    std::string_view explicit_output_path
) {
    const bool is_zero_pc = (guest_state.pc == 0u);
    const uint32_t fault_code = is_zero_pc ? kGuestHaltedToZeroFaultCode : kGuestRuntimeHaltFaultCode;
    const std::string_view effective_note =
        note.empty()
            ? (is_zero_pc ? std::string_view("Guest PPC halted at PC=0x00000000 (Jump-to-Zero)")
                          : std::string_view("Guest PPC runtime halt"))
            : note;

    return synthesize_crash_dump(
        guest_state,
        fault_code,
        0ull,
        0ull,
        false,
        read_be32,
        effective_note,
        callstack_lrs,
        explicit_output_path
    );
}

PpcHaltSynthesisResult VjPpcExecBridge::synthesize_crash_dump(
    const GuestPpcCrashState& guest_state,
    uint32_t fault_code,
    uint64_t native_fault_ip,
    uint64_t native_fault_addr,
    bool is_write_violation,
    const ReadBe32Fn& read_be32,
    std::string_view note,
    const std::vector<uint32_t>& callstack_lrs,
    std::string_view explicit_output_path
) {
    PpcHaltSynthesisResult result{};
    result.halted_to_zero = (guest_state.pc == 0u);
    if (result.halted_to_zero) {
        ++zero_pc_halts_;
    }

    crash_handler_.record_guest_pc(guest_state.pc);
    crash_handler_.set_last_guest_state(guest_state);

    CrashTraceContextOptions trace_opts{};
    trace_opts.pc = guest_state.pc;
    trace_opts.lr = guest_state.lr;
    trace_opts.ctr = guest_state.ctr;
    trace_opts.sp = guest_state.sp;
    trace_opts.words_before = disasm_words_before_;
    trace_opts.words_after = disasm_words_after_;
    trace_opts.callstack_lrs = callstack_lrs;

    const std::string raw_trace = format_crash_trace_context(trace_opts, read_be32);
    result.disasm_trace = VjCrashDumpHandler::sanitize_diagnostic_text(raw_trace);

    std::string combined_note = VjCrashDumpHandler::sanitize_diagnostic_text(note);
    if (!result.disasm_trace.empty()) {
        if (!combined_note.empty()) {
            combined_note += "\n";
        }
        combined_note += "=== PPC Disassembly Context ===\n";
        combined_note += result.disasm_trace;
    }

    result.crash_context = crash_handler_.build_context(
        fault_code,
        native_fault_ip,
        native_fault_addr,
        is_write_violation,
        combined_note
    );

    const std::string formatted_report =
        VjCrashDumpHandler::format_crash_report_text(result.crash_context);
    result.sanitized_report = VjCrashDumpHandler::sanitize_diagnostic_text(formatted_report);
    result.synthesized = true;
    ++crash_dumps_synthesized_;

    const bool should_write = !explicit_output_path.empty() || auto_write_crash_file_;
    if (should_write) {
        result.output_file_path = explicit_output_path.empty()
                                      ? build_default_crash_file_path(guest_state.frame_count)
                                      : std::string(explicit_output_path);

        const std::filesystem::path target_path(result.output_file_path);
        const std::filesystem::path parent_dir = target_path.parent_path();
        if (!parent_dir.empty()) {
            std::error_code dir_ec;
            std::filesystem::create_directories(parent_dir, dir_ec);
        }

        std::string write_err;
        result.wrote_file = VjCrashDumpHandler::write_crash_report_file(
            result.output_file_path,
            result.crash_context,
            write_err
        );
        result.file_error = write_err;
    }

    return result;
}

PpcExecBridgeStats VjPpcExecBridge::stats() const {
    PpcExecBridgeStats out{};
    out.block_cache = block_cache_.stats();
    out.telemetry = telemetry_.summarize();
    out.lookup_requests = lookup_requests_;
    out.zero_pc_halts = zero_pc_halts_;
    out.crash_dumps_synthesized = crash_dumps_synthesized_;
    out.frames_pushed = frames_pushed_;
    return out;
}

std::string VjPpcExecBridge::build_default_crash_file_path(uint32_t frame_count) const {
    char filename_buf[96]{};
    std::snprintf(
        filename_buf,
        sizeof(filename_buf),
        "vj_ppc_halt_frame_%06u_%llu.txt",
        frame_count,
        static_cast<unsigned long long>(crash_dumps_synthesized_)
    );
    const std::filesystem::path full_path =
        std::filesystem::path(crash_output_dir_) / std::filesystem::path(filename_buf);
    return full_path.string();
}

} // namespace vj::runtime
