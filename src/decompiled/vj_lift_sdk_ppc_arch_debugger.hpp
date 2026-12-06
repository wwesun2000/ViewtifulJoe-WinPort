#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Lifted Dolphin SDK Units:
//   PPCArch.o (20), DebuggerDriver.o (12), db.o (3), tealeaf.o (5)
// Every 0x80xxxxxx entry address is verbatim from re_data/vj_sdk_matches.json
// and verified present in re_data/vj_text_symbols.json (.text 0x80003100..0x801F6760).
// Standalone C++20 (/std:c++20 /W4 /utf-8 clean), zero <windows.h> dependency.
// ============================================================================

#include "decompiled/vj_decomp_dispatch_registry.hpp"
#include "runtime/vj_ppc_runtime.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vj::decompiled {

struct PpcArchSdkEntryDescriptor {
    uint32_t         ppc_va = 0u;
    uint32_t         byte_size = 0u;
    const char*      unit_name = "";
    const char*      symbol_name = "";
    LiftedDispatchFn handler = nullptr;
};

struct PpcArchDebuggerStats {
    uint64_t spr_reads = 0ull;
    uint64_t spr_writes = 0ull;
    uint64_t halt_calls = 0ull;
    uint64_t db_init_calls = 0ull;
    uint64_t db_printf_calls = 0ull;
    uint64_t dbg_reads = 0ull;
    uint64_t dbg_writes = 0ull;
    uint64_t dbg_exi_imm_calls = 0ull;
    uint64_t tealeaf_calls = 0ull;
    bool     db_initialized = false;
    bool     comm_initialized = false;
    bool     interrupts_initialized = false;
    bool     speculation_disabled = false;
    bool     fp_non_ieee_enabled = false;
    bool     cpu_halted = false;
};

class VjLiftSdkPpcArchDebugger {
public:
    // Verified GVFJ08 .text bounds from re_data/vj_text_symbols.json
    static constexpr uint32_t kTextStart = 0x80003100u;
    static constexpr uint32_t kTextEnd   = 0x801F6760u;

    // PPCArch.o (20 verified entry points)
    static constexpr uint32_t kVaPPCMfmsr              = 0x801BD2F0u;
    static constexpr uint32_t kVaPPCMtmsr              = 0x801BD2F8u;
    static constexpr uint32_t kVaPPCMfhid0             = 0x801BD300u;
    static constexpr uint32_t kVaPPCMthid0             = 0x801BD308u;
    static constexpr uint32_t kVaPPCMfl2cr             = 0x801BD310u;
    static constexpr uint32_t kVaPPCMtl2cr             = 0x801BD318u;
    static constexpr uint32_t kVaPPCHalt               = 0x801BD330u;
    static constexpr uint32_t kVaPPCMtmmcr0            = 0x801BD344u;
    static constexpr uint32_t kVaPPCMtmmcr1            = 0x801BD34Cu;
    static constexpr uint32_t kVaPPCMtpmc1             = 0x801BD354u;
    static constexpr uint32_t kVaPPCMtpmc2             = 0x801BD35Cu;
    static constexpr uint32_t kVaPPCMtpmc3             = 0x801BD364u;
    static constexpr uint32_t kVaPPCMtpmc4             = 0x801BD36Cu;
    static constexpr uint32_t kVaPPCMffpscr            = 0x801BD374u;
    static constexpr uint32_t kVaPPCMtfpscr            = 0x801BD394u;
    static constexpr uint32_t kVaPPCMfhid2             = 0x801BD3BCu;
    static constexpr uint32_t kVaPPCMthid2             = 0x801BD3C4u;
    static constexpr uint32_t kVaPPCMtwpar             = 0x801BD3CCu;
    static constexpr uint32_t kVaPPCDisableSpeculation = 0x801BD3D4u;
    static constexpr uint32_t kVaPPCSetFpNonIEEEMode   = 0x801BD3FCu;

    // DebuggerDriver.o (12 verified entry points)
    static constexpr uint32_t kVaDBWrite               = 0x801EEBD0u;
    static constexpr uint32_t kVaDBRead                = 0x801EEE30u;
    static constexpr uint32_t kVaDBQueryData           = 0x801EEEBCu;
    static constexpr uint32_t kVaDBInitInterrupts      = 0x801EEF58u;
    static constexpr uint32_t kVaDBInitComm            = 0x801EEFACu;
    static constexpr uint32_t kVaDBGHandler            = 0x801EF024u;
    static constexpr uint32_t kVaMWCallback            = 0x801EF064u;
    static constexpr uint32_t kVaDBGReadStatus         = 0x801EF0A0u;
    static constexpr uint32_t kVaDBGWrite              = 0x801EF14Cu;
    static constexpr uint32_t kVaDBGRead               = 0x801EF228u;
    static constexpr uint32_t kVaDBGReadMailbox        = 0x801EF304u;
    static constexpr uint32_t kVaDBGEXIImm             = 0x801EF3B0u;

    // db.o (3 verified entry points)
    static constexpr uint32_t kVaDBInit                = 0x801C7F8Cu;
    static constexpr uint32_t kVaDBIsExceptionMarked   = 0x801C800Cu;
    static constexpr uint32_t kVaDBPrintf              = 0x801C8028u;

    // tealeaf.o (5 verified entry points)
    static constexpr uint32_t kVaTealeafEntry0         = 0x801B3B9Cu;
    static constexpr uint32_t kVaTealeafEntry1         = 0x801B3BE4u;
    static constexpr uint32_t kVaTealeafEntry2         = 0x801B3BE8u;
    static constexpr uint32_t kVaTealeafEntry3         = 0x801B3BECu;
    static constexpr uint32_t kVaTealeafEntry4         = 0x801B3BF0u;

    // Architectural SPR bit constants (Gekko 750CXe)
    static constexpr uint32_t kHid0SpdBit              = 0x00000200u; // Speculation Disable
    static constexpr uint32_t kFpscrNiBit              = 0x00000004u; // Non-IEEE mode

    static constexpr size_t kVerifiedEntryCount = 40u;

    VjLiftSdkPpcArchDebugger() = default;
    explicit VjLiftSdkPpcArchDebugger(vj::runtime::PPCContext* external_ctx) noexcept;

    void reset() noexcept;
    void bind_ppc_context(vj::runtime::PPCContext* external_ctx) noexcept;
    [[nodiscard]] vj::runtime::PPCContext& ppc_context() noexcept;
    [[nodiscard]] const vj::runtime::PPCContext& ppc_context() const noexcept;

    // Direct C++ helpers for PPCArch.o SPR operations
    [[nodiscard]] uint32_t ppc_mfmsr() noexcept;
    void ppc_mtmsr(uint32_t val) noexcept;
    [[nodiscard]] uint32_t ppc_mfhid0() noexcept;
    void ppc_mthid0(uint32_t val) noexcept;
    [[nodiscard]] uint32_t ppc_mfhid2() noexcept;
    void ppc_mthid2(uint32_t val) noexcept;
    [[nodiscard]] uint32_t ppc_mfl2cr() noexcept;
    void ppc_mtl2cr(uint32_t val) noexcept;
    void ppc_mtwpar(uint32_t val) noexcept;
    void ppc_mtmmcr0(uint32_t val) noexcept;
    void ppc_mtmmcr1(uint32_t val) noexcept;
    void ppc_mtpmc(uint32_t index_1based, uint32_t val) noexcept;
    [[nodiscard]] uint32_t ppc_mffpscr() noexcept;
    void ppc_mtfpscr(uint32_t val) noexcept;
    void ppc_disable_speculation() noexcept;
    void ppc_set_fp_non_ieee_mode() noexcept;
    void ppc_halt() noexcept;

    // Direct C++ helpers for db.o & DebuggerDriver.o
    void db_init(uint32_t exception_mask = 0u) noexcept;
    void db_set_exception_mask(uint32_t mask) noexcept { exception_mark_mask_ = mask; }
    [[nodiscard]] bool db_is_exception_marked(uint32_t exc_vector) const noexcept;
    void db_printf_record(std::string_view message);
    void dbg_push_inbound_word(uint32_t word);
    [[nodiscard]] uint32_t dbg_query_data() const noexcept;
    [[nodiscard]] uint32_t dbg_read_word() noexcept;
    void dbg_write_word(uint32_t word);
    void dbg_set_mailbox(uint32_t value) noexcept { mailbox_word_ = value; }
    [[nodiscard]] uint32_t dbg_read_mailbox() const noexcept { return mailbox_word_; }
    [[nodiscard]] uint32_t dbg_read_status() const noexcept;

    [[nodiscard]] const std::vector<uint32_t>& outbound_words() const noexcept { return outbound_words_; }
    [[nodiscard]] const std::vector<std::string>& printf_log() const noexcept { return printf_log_; }
    [[nodiscard]] const PpcArchDebuggerStats& stats() const noexcept { return stats_; }

    // Registry metadata & batch registration
    [[nodiscard]] static const std::array<PpcArchSdkEntryDescriptor, kVerifiedEntryCount>& descriptors() noexcept;
    [[nodiscard]] static size_t register_known_entries(DecompDispatchRegistry& registry);
    [[nodiscard]] static size_t register_all_handlers(
        DecompDispatchRegistry& registry,
        bool allow_override = false
    );

private:
    static VjLiftSdkPpcArchDebugger* as_self(void* user_ctx) noexcept;

    // LiftedDispatchFn trampolines (40 verified entry points)
    static int32_t thunk_ppc_mfmsr(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_ppc_mtmsr(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_ppc_mfhid0(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_ppc_mthid0(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_ppc_mfl2cr(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_ppc_mtl2cr(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_ppc_halt(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_ppc_mtmmcr0(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_ppc_mtmmcr1(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_ppc_mtpmc1(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_ppc_mtpmc2(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_ppc_mtpmc3(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_ppc_mtpmc4(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_ppc_mffpscr(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_ppc_mtfpscr(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_ppc_mfhid2(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_ppc_mthid2(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_ppc_mtwpar(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_ppc_disable_spec(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_ppc_set_fp_non_ieee(void* ctx, uint32_t a0, uint32_t a1);

    static int32_t thunk_db_write(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_db_read(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_db_query_data(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_db_init_interrupts(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_db_init_comm(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_dbg_handler(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_mw_callback(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_dbg_read_status(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_dbg_write(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_dbg_read(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_dbg_read_mailbox(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_dbg_exi_imm(void* ctx, uint32_t a0, uint32_t a1);

    static int32_t thunk_db_init(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_db_is_exc_marked(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_db_printf(void* ctx, uint32_t a0, uint32_t a1);

    static int32_t thunk_tealeaf_entry(void* ctx, uint32_t a0, uint32_t a1);

    vj::runtime::PPCContext  owned_ctx_{};
    vj::runtime::PPCContext* ctx_ptr_            = nullptr;
    uint32_t                 exception_mark_mask_ = 0u;
    uint32_t                 mailbox_word_        = 0u;
    uint32_t                 last_exi_word_       = 0u;
    std::vector<uint32_t>    inbound_words_{};
    std::vector<uint32_t>    outbound_words_{};
    std::vector<std::string> printf_log_{};
    PpcArchDebuggerStats     stats_{};
};

} // namespace vj::decompiled
