#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Deterministic Savestate & TAS Desync Verifier
// Computes deterministic FNV-1a (64-bit) and IEEE 802.3 CRC32 multi-region
// hashes across MEM1, ARAM, PPC registers (GPR/FPR/PS/GQR/FPSCR/CR), GX FIFO
// counters, and frame index with page-level mismatch localization.
// Standalone C++20, zero Win32 header dependency.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "vj_ppc_runtime.hpp"

namespace vj::runtime {

struct SavestateRegionRangeMismatch {
    std::string region{};
    uint32_t    start_offset = 0u;
    uint32_t    end_offset   = 0u;
    uint64_t    hash_a       = 0ull;
    uint64_t    hash_b       = 0ull;
};

struct SavestateGprMismatch {
    uint32_t reg_index = 0u;
    uint32_t value_a   = 0u;
    uint32_t value_b   = 0u;
};

struct SavestateCheckpoint {
    uint64_t frame_index = 0ull;

    // Multi-region FNV-1a 64-bit hashes
    uint64_t mem1_fnv1a     = 0ull;
    uint64_t aram_fnv1a     = 0ull;
    uint64_t gpr_fnv1a      = 0ull;
    uint64_t fpr_fnv1a      = 0ull;
    uint64_t ps_fnv1a       = 0ull;
    uint64_t gqr_fnv1a      = 0ull;
    uint64_t spr_fnv1a      = 0ull;
    uint64_t gx_fnv1a       = 0ull;
    uint64_t combined_fnv1a = 0ull;

    // IEEE 802.3 CRC32 hashes
    uint32_t mem1_crc32     = 0u;
    uint32_t aram_crc32     = 0u;
    uint32_t ppc_crc32      = 0u;
    uint32_t combined_crc32 = 0u;

    // Exact GPR & key SPR snapshot for pinpointing register desyncs
    std::array<uint32_t, 32> gpr{};
    uint32_t pc         = 0u;
    uint32_t lr         = 0u;
    uint32_t ctr        = 0u;
    uint32_t xer        = 0u;
    uint32_t msr        = 0u;
    uint32_t cr_packed  = 0u;
    uint32_t fpscr      = 0u;
    uint64_t insn_count = 0ull;

    // 64 KiB page hashes for localized MEM1/ARAM diff reporting
    uint32_t              page_size_bytes = 65536u;
    std::vector<uint64_t> mem1_page_hashes{};
    std::vector<uint64_t> aram_page_hashes{};
};

struct SavestateDesyncReport {
    bool                                     identical             = true;
    uint64_t                                 frame_a               = 0ull;
    uint64_t                                 frame_b               = 0ull;
    bool                                     frame_mismatch        = false;
    bool                                     mem1_mismatch         = false;
    bool                                     aram_mismatch         = false;
    bool                                     gpr_mismatch          = false;
    bool                                     fpr_mismatch          = false;
    bool                                     ps_mismatch           = false;
    bool                                     gqr_mismatch          = false;
    bool                                     spr_mismatch          = false;
    bool                                     gx_mismatch           = false;
    std::vector<std::string>                 mismatched_subsystems{};
    std::vector<SavestateGprMismatch>        gpr_mismatches{};
    std::vector<SavestateRegionRangeMismatch> range_mismatches{};
};

class VjSavestateVerifier {
public:
    static constexpr uint32_t kDefaultPageSizeBytes = 65536u;

    [[nodiscard]] static uint64_t fnv1a_64(const void* data, size_t len, uint64_t seed = 14695981039346656037ull) noexcept;
    [[nodiscard]] static uint32_t crc32_ieee(const void* data, size_t len, uint32_t seed = 0u) noexcept;

    [[nodiscard]] static SavestateCheckpoint capture_checkpoint(
        uint64_t frame_idx,
        const PPCContext& ctx,
        const Memory& mem,
        uint32_t page_size_bytes = kDefaultPageSizeBytes
    );

    [[nodiscard]] static SavestateDesyncReport compare_checkpoints(
        const SavestateCheckpoint& a,
        const SavestateCheckpoint& b
    );

    [[nodiscard]] static std::string format_desync_report_json(
        const SavestateDesyncReport& report
    );

private:
    static std::string hex_u32(uint32_t v);
    static std::string hex_u64(uint64_t v);
};

} // namespace vj::runtime
