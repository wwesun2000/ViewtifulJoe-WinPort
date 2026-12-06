#include "decompiled/vj_lift_sdk_ppc_arch_debugger.hpp"

#include <cstdio>

namespace vj::decompiled {

VjLiftSdkPpcArchDebugger::VjLiftSdkPpcArchDebugger(vj::runtime::PPCContext* external_ctx) noexcept
    : ctx_ptr_(external_ctx) {}

void VjLiftSdkPpcArchDebugger::reset() noexcept {
    owned_ctx_ = vj::runtime::PPCContext{};
    exception_mark_mask_ = 0u;
    mailbox_word_ = 0u;
    last_exi_word_ = 0u;
    inbound_words_.clear();
    outbound_words_.clear();
    printf_log_.clear();
    stats_ = PpcArchDebuggerStats{};
}

void VjLiftSdkPpcArchDebugger::bind_ppc_context(vj::runtime::PPCContext* external_ctx) noexcept {
    ctx_ptr_ = external_ctx;
}

vj::runtime::PPCContext& VjLiftSdkPpcArchDebugger::ppc_context() noexcept {
    return (ctx_ptr_ != nullptr) ? *ctx_ptr_ : owned_ctx_;
}

const vj::runtime::PPCContext& VjLiftSdkPpcArchDebugger::ppc_context() const noexcept {
    return (ctx_ptr_ != nullptr) ? *ctx_ptr_ : owned_ctx_;
}

uint32_t VjLiftSdkPpcArchDebugger::ppc_mfmsr() noexcept {
    ++stats_.spr_reads;
    return ppc_context().msr;
}

void VjLiftSdkPpcArchDebugger::ppc_mtmsr(uint32_t val) noexcept {
    ++stats_.spr_writes;
    ppc_context().msr = val;
}

uint32_t VjLiftSdkPpcArchDebugger::ppc_mfhid0() noexcept {
    ++stats_.spr_reads;
    return ppc_context().hid0;
}

void VjLiftSdkPpcArchDebugger::ppc_mthid0(uint32_t val) noexcept {
    ++stats_.spr_writes;
    ppc_context().hid0 = val;
    stats_.speculation_disabled = (val & kHid0SpdBit) != 0u;
}

uint32_t VjLiftSdkPpcArchDebugger::ppc_mfhid2() noexcept {
    ++stats_.spr_reads;
    return ppc_context().hid2;
}

void VjLiftSdkPpcArchDebugger::ppc_mthid2(uint32_t val) noexcept {
    ++stats_.spr_writes;
    ppc_context().hid2 = val;
}

uint32_t VjLiftSdkPpcArchDebugger::ppc_mfl2cr() noexcept {
    ++stats_.spr_reads;
    return ppc_context().l2cr;
}

void VjLiftSdkPpcArchDebugger::ppc_mtl2cr(uint32_t val) noexcept {
    ++stats_.spr_writes;
    ppc_context().l2cr = val;
}

void VjLiftSdkPpcArchDebugger::ppc_mtwpar(uint32_t val) noexcept {
    ++stats_.spr_writes;
    ppc_context().wpar = val;
}

void VjLiftSdkPpcArchDebugger::ppc_mtmmcr0(uint32_t val) noexcept {
    ++stats_.spr_writes;
    ppc_context().mmcr0 = val;
}

void VjLiftSdkPpcArchDebugger::ppc_mtmmcr1(uint32_t val) noexcept {
    ++stats_.spr_writes;
    ppc_context().mmcr1 = val;
}

void VjLiftSdkPpcArchDebugger::ppc_mtpmc(uint32_t index_1based, uint32_t val) noexcept {
    if (index_1based >= 1u && index_1based <= 4u) {
        ++stats_.spr_writes;
        ppc_context().pmc[index_1based - 1u] = val;
    }
}

uint32_t VjLiftSdkPpcArchDebugger::ppc_mffpscr() noexcept {
    ++stats_.spr_reads;
    return ppc_context().fpscr;
}

void VjLiftSdkPpcArchDebugger::ppc_mtfpscr(uint32_t val) noexcept {
    ++stats_.spr_writes;
    ppc_context().fpscr = val;
    stats_.fp_non_ieee_enabled = (val & kFpscrNiBit) != 0u;
}

void VjLiftSdkPpcArchDebugger::ppc_disable_speculation() noexcept {
    ++stats_.spr_writes;
    ppc_context().hid0 |= kHid0SpdBit;
    stats_.speculation_disabled = true;
}

void VjLiftSdkPpcArchDebugger::ppc_set_fp_non_ieee_mode() noexcept {
    ++stats_.spr_writes;
    ppc_context().fpscr |= kFpscrNiBit;
    stats_.fp_non_ieee_enabled = true;
}

void VjLiftSdkPpcArchDebugger::ppc_halt() noexcept {
    ++stats_.halt_calls;
    stats_.cpu_halted = true;
    ppc_context().panic_halted = true;
}

void VjLiftSdkPpcArchDebugger::db_init(uint32_t exception_mask) noexcept {
    ++stats_.db_init_calls;
    stats_.db_initialized = true;
    exception_mark_mask_ = exception_mask;
}

bool VjLiftSdkPpcArchDebugger::db_is_exception_marked(uint32_t exc_vector) const noexcept {
    if (exc_vector >= 32u) {
        return false;
    }
    return ((exception_mark_mask_ >> exc_vector) & 1u) != 0u;
}

void VjLiftSdkPpcArchDebugger::db_printf_record(std::string_view message) {
    ++stats_.db_printf_calls;
    printf_log_.emplace_back(message);
}

void VjLiftSdkPpcArchDebugger::dbg_push_inbound_word(uint32_t word) {
    inbound_words_.push_back(word);
}

uint32_t VjLiftSdkPpcArchDebugger::dbg_query_data() const noexcept {
    return static_cast<uint32_t>(inbound_words_.size() * sizeof(uint32_t));
}

uint32_t VjLiftSdkPpcArchDebugger::dbg_read_word() noexcept {
    ++stats_.dbg_reads;
    if (inbound_words_.empty()) {
        return 0u;
    }
    const uint32_t v = inbound_words_.front();
    inbound_words_.erase(inbound_words_.begin());
    return v;
}

void VjLiftSdkPpcArchDebugger::dbg_write_word(uint32_t word) {
    ++stats_.dbg_writes;
    outbound_words_.push_back(word);
}

uint32_t VjLiftSdkPpcArchDebugger::dbg_read_status() const noexcept {
    uint32_t status = 0u;
    if (stats_.comm_initialized) {
        status |= 0x01u;
    }
    if (stats_.interrupts_initialized) {
        status |= 0x02u;
    }
    if (!inbound_words_.empty()) {
        status |= 0x04u;
    }
    if (!outbound_words_.empty()) {
        status |= 0x08u;
    }
    return status;
}

VjLiftSdkPpcArchDebugger* VjLiftSdkPpcArchDebugger::as_self(void* user_ctx) noexcept {
    return static_cast<VjLiftSdkPpcArchDebugger*>(user_ctx);
}

int32_t VjLiftSdkPpcArchDebugger::thunk_ppc_mfmsr(void* ctx, uint32_t, uint32_t) {
    auto* self = as_self(ctx);
    return self ? static_cast<int32_t>(self->ppc_mfmsr()) : -1;
}

int32_t VjLiftSdkPpcArchDebugger::thunk_ppc_mtmsr(void* ctx, uint32_t a0, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    self->ppc_mtmsr(a0);
    return 0;
}

int32_t VjLiftSdkPpcArchDebugger::thunk_ppc_mfhid0(void* ctx, uint32_t, uint32_t) {
    auto* self = as_self(ctx);
    return self ? static_cast<int32_t>(self->ppc_mfhid0()) : -1;
}

int32_t VjLiftSdkPpcArchDebugger::thunk_ppc_mthid0(void* ctx, uint32_t a0, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    self->ppc_mthid0(a0);
    return 0;
}

int32_t VjLiftSdkPpcArchDebugger::thunk_ppc_mfl2cr(void* ctx, uint32_t, uint32_t) {
    auto* self = as_self(ctx);
    return self ? static_cast<int32_t>(self->ppc_mfl2cr()) : -1;
}

int32_t VjLiftSdkPpcArchDebugger::thunk_ppc_mtl2cr(void* ctx, uint32_t a0, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    self->ppc_mtl2cr(a0);
    return 0;
}

int32_t VjLiftSdkPpcArchDebugger::thunk_ppc_halt(void* ctx, uint32_t, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    self->ppc_halt();
    return 0;
}

int32_t VjLiftSdkPpcArchDebugger::thunk_ppc_mtmmcr0(void* ctx, uint32_t a0, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    self->ppc_mtmmcr0(a0);
    return 0;
}

int32_t VjLiftSdkPpcArchDebugger::thunk_ppc_mtmmcr1(void* ctx, uint32_t a0, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    self->ppc_mtmmcr1(a0);
    return 0;
}

int32_t VjLiftSdkPpcArchDebugger::thunk_ppc_mtpmc1(void* ctx, uint32_t a0, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    self->ppc_mtpmc(1u, a0);
    return 0;
}

int32_t VjLiftSdkPpcArchDebugger::thunk_ppc_mtpmc2(void* ctx, uint32_t a0, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    self->ppc_mtpmc(2u, a0);
    return 0;
}

int32_t VjLiftSdkPpcArchDebugger::thunk_ppc_mtpmc3(void* ctx, uint32_t a0, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    self->ppc_mtpmc(3u, a0);
    return 0;
}

int32_t VjLiftSdkPpcArchDebugger::thunk_ppc_mtpmc4(void* ctx, uint32_t a0, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    self->ppc_mtpmc(4u, a0);
    return 0;
}

int32_t VjLiftSdkPpcArchDebugger::thunk_ppc_mffpscr(void* ctx, uint32_t, uint32_t) {
    auto* self = as_self(ctx);
    return self ? static_cast<int32_t>(self->ppc_mffpscr()) : -1;
}

int32_t VjLiftSdkPpcArchDebugger::thunk_ppc_mtfpscr(void* ctx, uint32_t a0, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    self->ppc_mtfpscr(a0);
    return 0;
}

int32_t VjLiftSdkPpcArchDebugger::thunk_ppc_mfhid2(void* ctx, uint32_t, uint32_t) {
    auto* self = as_self(ctx);
    return self ? static_cast<int32_t>(self->ppc_mfhid2()) : -1;
}

int32_t VjLiftSdkPpcArchDebugger::thunk_ppc_mthid2(void* ctx, uint32_t a0, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    self->ppc_mthid2(a0);
    return 0;
}

int32_t VjLiftSdkPpcArchDebugger::thunk_ppc_mtwpar(void* ctx, uint32_t a0, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    self->ppc_mtwpar(a0);
    return 0;
}

int32_t VjLiftSdkPpcArchDebugger::thunk_ppc_disable_spec(void* ctx, uint32_t, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    self->ppc_disable_speculation();
    return 0;
}

int32_t VjLiftSdkPpcArchDebugger::thunk_ppc_set_fp_non_ieee(void* ctx, uint32_t, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    self->ppc_set_fp_non_ieee_mode();
    return 0;
}

int32_t VjLiftSdkPpcArchDebugger::thunk_db_write(void* ctx, uint32_t a0, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    self->dbg_write_word(a0);
    return 4;
}

int32_t VjLiftSdkPpcArchDebugger::thunk_db_read(void* ctx, uint32_t, uint32_t) {
    auto* self = as_self(ctx);
    return self ? static_cast<int32_t>(self->dbg_read_word()) : -1;
}

int32_t VjLiftSdkPpcArchDebugger::thunk_db_query_data(void* ctx, uint32_t, uint32_t) {
    auto* self = as_self(ctx);
    return self ? static_cast<int32_t>(self->dbg_query_data()) : -1;
}

int32_t VjLiftSdkPpcArchDebugger::thunk_db_init_interrupts(void* ctx, uint32_t, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    self->stats_.interrupts_initialized = true;
    return 0;
}

int32_t VjLiftSdkPpcArchDebugger::thunk_db_init_comm(void* ctx, uint32_t, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    self->stats_.comm_initialized = true;
    return 0;
}

int32_t VjLiftSdkPpcArchDebugger::thunk_dbg_handler(void* ctx, uint32_t a0, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    self->mailbox_word_ = a0;
    return 0;
}

int32_t VjLiftSdkPpcArchDebugger::thunk_mw_callback(void* ctx, uint32_t a0, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    self->mailbox_word_ = a0;
    return 0;
}

int32_t VjLiftSdkPpcArchDebugger::thunk_dbg_read_status(void* ctx, uint32_t, uint32_t) {
    auto* self = as_self(ctx);
    return self ? static_cast<int32_t>(self->dbg_read_status()) : -1;
}

int32_t VjLiftSdkPpcArchDebugger::thunk_dbg_write(void* ctx, uint32_t a0, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    self->dbg_write_word(a0);
    return 0;
}

int32_t VjLiftSdkPpcArchDebugger::thunk_dbg_read(void* ctx, uint32_t, uint32_t) {
    auto* self = as_self(ctx);
    return self ? static_cast<int32_t>(self->dbg_read_word()) : -1;
}

int32_t VjLiftSdkPpcArchDebugger::thunk_dbg_read_mailbox(void* ctx, uint32_t, uint32_t) {
    auto* self = as_self(ctx);
    return self ? static_cast<int32_t>(self->dbg_read_mailbox()) : -1;
}

int32_t VjLiftSdkPpcArchDebugger::thunk_dbg_exi_imm(void* ctx, uint32_t a0, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    ++self->stats_.dbg_exi_imm_calls;
    self->last_exi_word_ = a0;
    return static_cast<int32_t>(self->last_exi_word_);
}

int32_t VjLiftSdkPpcArchDebugger::thunk_db_init(void* ctx, uint32_t a0, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    self->db_init(a0);
    return 0;
}

int32_t VjLiftSdkPpcArchDebugger::thunk_db_is_exc_marked(void* ctx, uint32_t a0, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    return self->db_is_exception_marked(a0) ? 1 : 0;
}

int32_t VjLiftSdkPpcArchDebugger::thunk_db_printf(void* ctx, uint32_t a0, uint32_t a1) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    char buf[64]{};
    std::snprintf(buf, sizeof(buf), "DBPrintf(fmt=0x%08X, arg=0x%08X)", a0, a1);
    self->db_printf_record(buf);
    return 0;
}

int32_t VjLiftSdkPpcArchDebugger::thunk_tealeaf_entry(void* ctx, uint32_t a0, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    ++self->stats_.tealeaf_calls;
    return static_cast<int32_t>(a0);
}

const std::array<PpcArchSdkEntryDescriptor, VjLiftSdkPpcArchDebugger::kVerifiedEntryCount>&
VjLiftSdkPpcArchDebugger::descriptors() noexcept {
    static constexpr std::array<PpcArchSdkEntryDescriptor, kVerifiedEntryCount> kTable{{
        // PPCArch.o (20)
        {kVaPPCMfmsr,              8u,   "PPCArch.o",        "PPCMfmsr",              &thunk_ppc_mfmsr},
        {kVaPPCMtmsr,              8u,   "PPCArch.o",        "PPCMtmsr",              &thunk_ppc_mtmsr},
        {kVaPPCMfhid0,             8u,   "PPCArch.o",        "PPCMfhid0",             &thunk_ppc_mfhid0},
        {kVaPPCMthid0,             8u,   "PPCArch.o",        "PPCMthid0",             &thunk_ppc_mthid0},
        {kVaPPCMfl2cr,             8u,   "PPCArch.o",        "PPCMfl2cr",             &thunk_ppc_mfl2cr},
        {kVaPPCMtl2cr,             8u,   "PPCArch.o",        "PPCMtl2cr",             &thunk_ppc_mtl2cr},
        {kVaPPCHalt,               20u,  "PPCArch.o",        "PPCHalt",               &thunk_ppc_halt},
        {kVaPPCMtmmcr0,            8u,   "PPCArch.o",        "PPCMtmmcr0",            &thunk_ppc_mtmmcr0},
        {kVaPPCMtmmcr1,            8u,   "PPCArch.o",        "PPCMtmmcr1",            &thunk_ppc_mtmmcr1},
        {kVaPPCMtpmc1,             8u,   "PPCArch.o",        "PPCMtpmc1",             &thunk_ppc_mtpmc1},
        {kVaPPCMtpmc2,             8u,   "PPCArch.o",        "PPCMtpmc2",             &thunk_ppc_mtpmc2},
        {kVaPPCMtpmc3,             8u,   "PPCArch.o",        "PPCMtpmc3",             &thunk_ppc_mtpmc3},
        {kVaPPCMtpmc4,             8u,   "PPCArch.o",        "PPCMtpmc4",             &thunk_ppc_mtpmc4},
        {kVaPPCMffpscr,            32u,  "PPCArch.o",        "PPCMffpscr",            &thunk_ppc_mffpscr},
        {kVaPPCMtfpscr,            40u,  "PPCArch.o",        "PPCMtfpscr",            &thunk_ppc_mtfpscr},
        {kVaPPCMfhid2,             8u,   "PPCArch.o",        "PPCMfhid2",             &thunk_ppc_mfhid2},
        {kVaPPCMthid2,             8u,   "PPCArch.o",        "PPCMthid2",             &thunk_ppc_mthid2},
        {kVaPPCMtwpar,             8u,   "PPCArch.o",        "PPCMtwpar",             &thunk_ppc_mtwpar},
        {kVaPPCDisableSpeculation, 40u,  "PPCArch.o",        "PPCDisableSpeculation", &thunk_ppc_disable_spec},
        {kVaPPCSetFpNonIEEEMode,   8u,   "PPCArch.o",        "PPCSetFpNonIEEEMode",   &thunk_ppc_set_fp_non_ieee},
        // DebuggerDriver.o (12)
        {kVaDBWrite,               608u, "DebuggerDriver.o", "DBWrite",               &thunk_db_write},
        {kVaDBRead,                140u, "DebuggerDriver.o", "DBRead",                &thunk_db_read},
        {kVaDBQueryData,           156u, "DebuggerDriver.o", "DBQueryData",           &thunk_db_query_data},
        {kVaDBInitInterrupts,      84u,  "DebuggerDriver.o", "DBInitInterrupts",      &thunk_db_init_interrupts},
        {kVaDBInitComm,            120u, "DebuggerDriver.o", "DBInitComm",            &thunk_db_init_comm},
        {kVaDBGHandler,            64u,  "DebuggerDriver.o", "DBGHandler",            &thunk_dbg_handler},
        {kVaMWCallback,            60u,  "DebuggerDriver.o", "MWCallback",            &thunk_mw_callback},
        {kVaDBGReadStatus,         172u, "DebuggerDriver.o", "DBGReadStatus",         &thunk_dbg_read_status},
        {kVaDBGWrite,              220u, "DebuggerDriver.o", "DBGWrite",              &thunk_dbg_write},
        {kVaDBGRead,               220u, "DebuggerDriver.o", "DBGRead",               &thunk_dbg_read},
        {kVaDBGReadMailbox,        172u, "DebuggerDriver.o", "DBGReadMailbox",        &thunk_dbg_read_mailbox},
        {kVaDBGEXIImm,             664u, "DebuggerDriver.o", "DBGEXIImm",             &thunk_dbg_exi_imm},
        // db.o (3)
        {kVaDBInit,                40u,  "db.o",             "DBInit",                &thunk_db_init},
        {kVaDBIsExceptionMarked,   28u,  "db.o",             "__DBIsExceptionMarked", &thunk_db_is_exc_marked},
        {kVaDBPrintf,              80u,  "db.o",             "DBPrintf",              &thunk_db_printf},
        // tealeaf.o (5)
        {kVaTealeafEntry0,         72u,  "tealeaf.o",        "tealeaf_stub_0",        &thunk_tealeaf_entry},
        {kVaTealeafEntry1,         4u,   "tealeaf.o",        "tealeaf_stub_1",        &thunk_tealeaf_entry},
        {kVaTealeafEntry2,         4u,   "tealeaf.o",        "tealeaf_stub_2",        &thunk_tealeaf_entry},
        {kVaTealeafEntry3,         4u,   "tealeaf.o",        "tealeaf_stub_3",        &thunk_tealeaf_entry},
        {kVaTealeafEntry4,         4u,   "tealeaf.o",        "tealeaf_stub_4",        &thunk_tealeaf_entry}
    }};
    return kTable;
}

size_t VjLiftSdkPpcArchDebugger::register_known_entries(DecompDispatchRegistry& registry) {
    size_t count = 0u;
    for (const auto& d : descriptors()) {
        if (registry.register_known_entry_point(d.ppc_va, d.symbol_name)) {
            ++count;
        }
    }
    return count;
}

size_t VjLiftSdkPpcArchDebugger::register_all_handlers(
    DecompDispatchRegistry& registry,
    bool allow_override
) {
    size_t registered = 0u;
    for (const auto& d : descriptors()) {
        const auto st = registry.register_handler(d.ppc_va, d.symbol_name, d.handler, allow_override);
        if (st == DispatchRegisterStatus::Ok) {
            ++registered;
        }
    }
    return registered;
}

} // namespace vj::decompiled
