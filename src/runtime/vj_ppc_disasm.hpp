#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room PowerPC Gekko + Paired-Singles Disassembler
// & Jump-to-Zero / Crash Window Diagnostic Formatter (zero external dependencies)
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace vj::runtime {

enum class PpcInsnCategory : uint8_t {
    Unknown = 0u,
    Integer,
    LoadStore,
    Branch,
    Spr,
    System,
    Float,
    PairedSingles
};

struct DecodedPpcInsn {
    uint32_t                pc                 = 0u;
    uint32_t                raw_word           = 0u;
    PpcInsnCategory         category           = PpcInsnCategory::Unknown;
    std::string             mnemonic;
    std::string             operands;
    std::string             full_text;
    bool                    is_branch          = false;
    bool                    is_link            = false;
    bool                    is_indirect_branch = false;
    bool                    is_return          = false;
    std::optional<uint32_t> branch_target;
};

struct CrashTraceContextOptions {
    uint32_t              pc           = 0u;
    uint32_t              lr           = 0u;
    uint32_t              ctr          = 0u;
    uint32_t              sp           = 0u;
    uint32_t              words_before = 4u;
    uint32_t              words_after  = 4u;
    std::vector<uint32_t> callstack_lrs;
};

using ReadBe32Fn = std::function<bool(uint32_t vaddr, uint32_t& out_word)>;

// Decodes a single 32-bit big-endian (host-endian uint32_t value) PowerPC Gekko / Paired-Singles instruction.
[[nodiscard]] DecodedPpcInsn decode_ppc_insn(uint32_t pc, uint32_t word);

// Formats a diagnostic disassembly window around PC and LR (with dedicated Jump-to-Zero callsite highlight).
[[nodiscard]] std::string format_crash_trace_context(
    const CrashTraceContextOptions& opts,
    const ReadBe32Fn& read_be32
);

// Convenience overload formatting a raw contiguous buffer of big-endian 32-bit instruction words.
[[nodiscard]] std::string format_crash_trace_context(
    const CrashTraceContextOptions& opts,
    uint32_t buffer_base_vaddr,
    const uint32_t* be_words,
    size_t word_count,
    bool words_are_host_endian = true
);

} // namespace vj::runtime
