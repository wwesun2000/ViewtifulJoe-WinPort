#include "vj_crash_dump_handler.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <iomanip>
#include <sstream>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace vj::runtime {

namespace {

VjCrashDumpHandler* g_active_crash_handler = nullptr;

bool is_ascii_alpha(char c) noexcept {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

bool is_path_stop_char(char c) noexcept {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' ||
           c == '"' || c == '\'' || c == '<' || c == '>' ||
           c == '|' || c == ';' || c == ',' || c == ')' ||
           c == ']' || c == '=';
}

bool is_sensitive_ext(std::string_view token) noexcept {
    const size_t dot = token.rfind('.');
    if (dot == std::string_view::npos || dot + 1u >= token.size()) {
        return false;
    }
    std::string ext;
    ext.reserve(token.size() - dot);
    for (size_t i = dot; i < token.size(); ++i) {
        ext.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(token[i]))));
    }
    return ext == ".iso" || ext == ".gcm" || ext == ".rvz" || ext == ".ciso" ||
           ext == ".dol" || ext == ".rel" || ext == ".eff" || ext == ".bkr" ||
           ext == ".sbb" || ext == ".tpl" || ext == ".h4m" || ext == ".dat";
}

std::string hex32(uint32_t v) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "0x%08X", v);
    return std::string(buf);
}

std::string hex64(uint64_t v) {
    char buf[24];
    std::snprintf(buf, sizeof(buf), "0x%016llX", static_cast<unsigned long long>(v));
    return std::string(buf);
}

#ifdef _WIN32
bool is_fatal_win32_exception(DWORD code) noexcept {
    switch (code) {
    case EXCEPTION_ACCESS_VIOLATION:
    case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:
    case EXCEPTION_DATATYPE_MISALIGNMENT:
    case EXCEPTION_FLT_DIVIDE_BY_ZERO:
    case EXCEPTION_FLT_INVALID_OPERATION:
    case EXCEPTION_ILLEGAL_INSTRUCTION:
    case EXCEPTION_IN_PAGE_ERROR:
    case EXCEPTION_INT_DIVIDE_BY_ZERO:
    case EXCEPTION_PRIV_INSTRUCTION:
    case EXCEPTION_STACK_OVERFLOW:
        return true;
    default:
        return false;
    }
}

void write_win32_exception_dump(EXCEPTION_POINTERS* ep) noexcept {
    if (ep == nullptr || ep->ExceptionRecord == nullptr || g_active_crash_handler == nullptr) {
        return;
    }
    const DWORD code = ep->ExceptionRecord->ExceptionCode;
    const uint64_t ip = reinterpret_cast<uintptr_t>(ep->ExceptionRecord->ExceptionAddress);
    uint64_t fault_addr = 0ull;
    bool is_write = false;
    if (code == EXCEPTION_ACCESS_VIOLATION && ep->ExceptionRecord->NumberParameters >= 2u) {
        is_write   = (ep->ExceptionRecord->ExceptionInformation[0] == 1u);
        fault_addr = static_cast<uint64_t>(ep->ExceptionRecord->ExceptionInformation[1]);
    }
    const CrashReportContext ctx = g_active_crash_handler->build_context(
        static_cast<uint32_t>(code), ip, fault_addr, is_write, "Captured by Windows SEH/VEH"
    );
    std::string err;
    (void)VjCrashDumpHandler::write_crash_report_file("vj_crash_report_latest.txt", ctx, err);
}

LONG CALLBACK vj_vectored_handler(EXCEPTION_POINTERS* ep) {
    if (ep != nullptr && ep->ExceptionRecord != nullptr &&
        is_fatal_win32_exception(ep->ExceptionRecord->ExceptionCode)) {
        write_win32_exception_dump(ep);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

LONG WINAPI vj_unhandled_seh_filter(EXCEPTION_POINTERS* ep) {
    write_win32_exception_dump(ep);
    return EXCEPTION_EXECUTE_HANDLER;
}
#endif

} // namespace

VjCrashDumpHandler::~VjCrashDumpHandler() {
    uninstall_native_handler();
}

void VjCrashDumpHandler::record_guest_pc(uint32_t pc) noexcept {
    const uint64_t idx = pc_write_count_.fetch_add(1ull, std::memory_order_relaxed);
    pc_ring_[static_cast<size_t>(idx % kPcRingCapacity)].store(pc, std::memory_order_release);
}

void VjCrashDumpHandler::clear_pc_ring() noexcept {
    pc_write_count_.store(0ull, std::memory_order_release);
    for (auto& slot : pc_ring_) {
        slot.store(0u, std::memory_order_release);
    }
}

std::vector<uint32_t> VjCrashDumpHandler::snapshot_recent_pcs() const {
    const uint64_t total = pc_write_count_.load(std::memory_order_acquire);
    if (total == 0ull) {
        return {};
    }
    const size_t count = static_cast<size_t>(
        total < static_cast<uint64_t>(kPcRingCapacity) ? total : static_cast<uint64_t>(kPcRingCapacity)
    );
    const uint64_t oldest = total - static_cast<uint64_t>(count);

    std::vector<uint32_t> out;
    out.reserve(count);
    for (size_t i = 0u; i < count; ++i) {
        const size_t slot_idx = static_cast<size_t>((oldest + i) % kPcRingCapacity);
        out.push_back(pc_ring_[slot_idx].load(std::memory_order_acquire));
    }
    return out;
}

void VjCrashDumpHandler::set_runtime_metadata(
    std::string_view gpu_backend,
    std::string_view aspect_mode,
    std::string_view game_id,
    uint8_t game_revision,
    std::string_view build_tag
) {
    gpu_backend_   = std::string(gpu_backend);
    aspect_mode_   = std::string(aspect_mode);
    game_id_       = std::string(game_id);
    game_revision_ = game_revision;
    build_tag_     = std::string(build_tag);
}

void VjCrashDumpHandler::set_last_guest_state(const GuestPpcCrashState& state) noexcept {
    last_ppc_ = state;
}

void VjCrashDumpHandler::set_crash_output_directory(std::string_view dir_path) {
    output_dir_ = std::string(dir_path);
}

bool VjCrashDumpHandler::install_native_handler(bool use_vectored_handler) noexcept {
    if (handler_installed_.load(std::memory_order_acquire)) {
        return true;
    }
    g_active_crash_handler = this;
#ifdef _WIN32
    if (use_vectored_handler) {
        veh_handle_ = AddVectoredExceptionHandler(1u, vj_vectored_handler);
    }
    prev_seh_filter_ = reinterpret_cast<void*>(SetUnhandledExceptionFilter(vj_unhandled_seh_filter));
#else
    (void)use_vectored_handler;
    veh_handle_      = nullptr;
    prev_seh_filter_ = nullptr;
#endif
    handler_installed_.store(true, std::memory_order_release);
    return true;
}

void VjCrashDumpHandler::uninstall_native_handler() noexcept {
    if (!handler_installed_.exchange(false, std::memory_order_acq_rel)) {
        return;
    }
#ifdef _WIN32
    if (veh_handle_ != nullptr) {
        RemoveVectoredExceptionHandler(veh_handle_);
        veh_handle_ = nullptr;
    }
    SetUnhandledExceptionFilter(reinterpret_cast<LPTOP_LEVEL_EXCEPTION_FILTER>(prev_seh_filter_));
    prev_seh_filter_ = nullptr;
#else
    veh_handle_      = nullptr;
    prev_seh_filter_ = nullptr;
#endif
    if (g_active_crash_handler == this) {
        g_active_crash_handler = nullptr;
    }
}

CrashReportContext VjCrashDumpHandler::build_context(
    uint32_t native_exception_code,
    uint64_t native_fault_ip,
    uint64_t native_fault_addr,
    bool is_write_violation,
    std::string_view note
) const {
    CrashReportContext ctx;
    ctx.native_exception_code = native_exception_code;
    ctx.native_fault_ip    = native_fault_ip;
    ctx.native_fault_addr  = native_fault_addr;
    ctx.is_write_violation = is_write_violation;
    ctx.exception_note     = std::string(note);
    ctx.ppc                = last_ppc_;
    ctx.recent_guest_pcs   = snapshot_recent_pcs();
    ctx.gpu_backend        = gpu_backend_;
    ctx.aspect_mode        = aspect_mode_;
    ctx.game_id            = game_id_;
    ctx.game_revision      = game_revision_;
    ctx.build_tag          = build_tag_;
    return ctx;
}

const char* VjCrashDumpHandler::exception_code_name(uint32_t code) noexcept {
    constexpr uint32_t kNtStatusWarnBase = (uint32_t{1u} << 31u);
    switch (code) {
    case 0xC0000005u:                  return "EXCEPTION_ACCESS_VIOLATION";
    case 0xC0000006u:                  return "EXCEPTION_IN_PAGE_ERROR";
    case 0xC000001Du:                  return "EXCEPTION_ILLEGAL_INSTRUCTION";
    case 0xC000008Cu:                  return "EXCEPTION_ARRAY_BOUNDS_EXCEEDED";
    case 0xC000008Eu:                  return "EXCEPTION_FLT_DIVIDE_BY_ZERO";
    case 0xC0000090u:                  return "EXCEPTION_FLT_INVALID_OPERATION";
    case 0xC0000094u:                  return "EXCEPTION_INT_DIVIDE_BY_ZERO";
    case 0xC0000096u:                  return "EXCEPTION_PRIV_INSTRUCTION";
    case 0xC00000FDu:                  return "EXCEPTION_STACK_OVERFLOW";
    case (kNtStatusWarnBase | 0x0002u): return "EXCEPTION_DATATYPE_MISALIGNMENT";
    case (kNtStatusWarnBase | 0x0003u): return "EXCEPTION_BREAKPOINT";
    default:                           return "EXCEPTION_UNKNOWN";
    }
}

std::string VjCrashDumpHandler::sanitize_diagnostic_text(std::string_view raw_text) {
    std::string out;
    out.reserve(raw_text.size());

    size_t i = 0u;
    const size_t n = raw_text.size();

    while (i < n) {
        // 1) Windows drive-letter path: [A-Za-z]:[\/]...
        if (i + 2u < n && is_ascii_alpha(raw_text[i]) && raw_text[i + 1u] == ':' &&
            (raw_text[i + 2u] == '\\' || raw_text[i + 2u] == '/')) {
            size_t end = i + 3u;
            while (end < n && !is_path_stop_char(raw_text[end])) {
                ++end;
            }
            out += "<REDACTED_DRIVE_PATH>";
            i = end;
            continue;
        }

        // 2) Windows UNC path: \\server\share...
        if (i + 2u < n && raw_text[i] == '\\' && raw_text[i + 1u] == '\\' && !is_path_stop_char(raw_text[i + 2u])) {
            size_t end = i + 2u;
            while (end < n && !is_path_stop_char(raw_text[end])) {
                ++end;
            }
            out += "<REDACTED_UNC_PATH>";
            i = end;
            continue;
        }

        // 3) POSIX user home path: /Users/<name>/... or /home/<name>/...
        const bool is_users_prefix = (i + 7u <= n && raw_text.substr(i, 7u) == "/Users/");
        const bool is_home_prefix  = (i + 6u <= n && raw_text.substr(i, 6u) == "/home/");
        if (is_users_prefix || is_home_prefix) {
            size_t end = i + (is_users_prefix ? 7u : 6u);
            while (end < n && !is_path_stop_char(raw_text[end])) {
                ++end;
            }
            out += "<REDACTED_USER_PATH>";
            i = end;
            continue;
        }

        // 4) Standalone token ending with proprietary disc/asset extension (.iso/.gcm/.dol/.rel/...)
        if (!is_path_stop_char(raw_text[i])) {
            size_t end = i;
            while (end < n && !is_path_stop_char(raw_text[end])) {
                ++end;
            }
            const std::string_view token = raw_text.substr(i, end - i);
            if (is_sensitive_ext(token)) {
                out += "<REDACTED_DISC_ASSET>";
            } else {
                out.append(token.data(), token.size());
            }
            i = end;
            continue;
        }

        out.push_back(raw_text[i]);
        ++i;
    }

    return out;
}

std::string VjCrashDumpHandler::format_crash_report_text(const CrashReportContext& ctx) {
    std::ostringstream os;
    os << "=== Viewtiful Joe Static Recompilation Crash Report (Sanitized) ===\n";
    os << "GameID          : " << sanitize_diagnostic_text(ctx.game_id)
       << " (Rev " << static_cast<uint32_t>(ctx.game_revision) << ")\n";
    os << "BuildTag        : " << sanitize_diagnostic_text(ctx.build_tag) << "\n";
    os << "GpuBackend      : " << sanitize_diagnostic_text(ctx.gpu_backend) << "\n";
    os << "AspectMode      : " << sanitize_diagnostic_text(ctx.aspect_mode) << "\n";
    if (!ctx.source_iso_hint.empty()) {
        os << "DiscSource      : " << sanitize_diagnostic_text(ctx.source_iso_hint) << "\n";
    }
    os << "\n[Native Exception]\n";
    os << "Code            : " << hex32(ctx.native_exception_code)
       << " (" << exception_code_name(ctx.native_exception_code) << ")\n";
    os << "FaultIP         : " << hex64(ctx.native_fault_ip) << "\n";
    os << "FaultAddress    : " << hex64(ctx.native_fault_addr)
       << (ctx.is_write_violation ? " (WRITE)\n" : " (READ/EXEC)\n");
    if (!ctx.exception_note.empty()) {
        os << "Note            : " << sanitize_diagnostic_text(ctx.exception_note) << "\n";
    }

    os << "\n[Guest PPC State]\n";
    os << "FrameCount      : " << ctx.ppc.frame_count << "\n";
    os << "InsnCount       : " << ctx.ppc.insn_count << "\n";
    os << "PC              : " << hex32(ctx.ppc.pc) << "\n";
    os << "LR              : " << hex32(ctx.ppc.lr) << "\n";
    os << "CTR             : " << hex32(ctx.ppc.ctr) << "\n";
    os << "SP (r1)         : " << hex32(ctx.ppc.sp) << "\n";
    os << "CR              : " << hex32(ctx.ppc.cr) << "  XER : " << hex32(ctx.ppc.xer) << "\n";
    for (size_t i = 0u; i < ctx.ppc.r3_to_r12.size(); ++i) {
        const uint32_t reg_num = static_cast<uint32_t>(i + 3u);
        os << "r" << std::setw(2) << std::setfill('0') << reg_num << "             : "
           << hex32(ctx.ppc.r3_to_r12[i]);
        if ((i & 1u) == 1u) {
            os << "\n";
        } else {
            os << "    ";
        }
    }

    os << "\n[Recent Guest PC Ring Trace (Oldest -> Newest, " << ctx.recent_guest_pcs.size() << " entries)]\n";
    if (ctx.recent_guest_pcs.empty()) {
        os << "  (none recorded)\n";
    } else {
        for (size_t i = 0u; i < ctx.recent_guest_pcs.size(); ++i) {
            os << "  [" << std::setw(2) << std::setfill('0') << i << "] "
               << hex32(ctx.recent_guest_pcs[i]) << "\n";
        }
    }

    os << "=== End of Sanitized Crash Report ===\n";
    return os.str();
}

bool VjCrashDumpHandler::write_crash_report_file(
    const std::string& output_path,
    const CrashReportContext& ctx,
    std::string& out_err
) {
    out_err.clear();
    if (output_path.empty()) {
        out_err = "output_path cannot be empty";
        return false;
    }
    const std::string content = format_crash_report_text(ctx);
    std::ofstream ofs(output_path, std::ios::out | std::ios::trunc | std::ios::binary);
    if (!ofs.is_open()) {
        out_err = "failed to open crash report file for writing";
        return false;
    }
    ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
    ofs.flush();
    if (!ofs.good()) {
        out_err = "failed while writing crash report file";
        return false;
    }
    return true;
}

} // namespace vj::runtime
