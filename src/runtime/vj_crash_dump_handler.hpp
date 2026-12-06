#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vj::runtime {

struct GuestPpcCrashState {
    uint32_t                 pc          = 0u;
    uint32_t                 lr          = 0u;
    uint32_t                 ctr         = 0u;
    uint32_t                 sp          = 0u; // r1
    std::array<uint32_t, 10> r3_to_r12{};      // r3..r12
    uint32_t                 cr          = 0u;
    uint32_t                 xer         = 0u;
    uint32_t                 frame_count = 0u;
    uint64_t                 insn_count  = 0ull;
};

struct CrashReportContext {
    uint32_t               native_exception_code = 0u;
    uint64_t               native_fault_ip     = 0ull;
    uint64_t               native_fault_addr   = 0ull;
    bool                   is_write_violation  = false;
    std::string            exception_note;

    GuestPpcCrashState     ppc{};
    std::vector<uint32_t>  recent_guest_pcs;

    std::string            gpu_backend         = "Unknown";
    std::string            aspect_mode         = "16:9";
    std::string            game_id             = "GVFJ08";
    uint8_t                game_revision       = 0u;
    std::string            build_tag           = "vj-recomp-dev";
    std::string            source_iso_hint;    // Always redacted before output
};

// Lock-free recent guest PC ring buffer + sanitized zero-copyright crash report formatter
// + Windows SEH / Vectored Exception Handler lifecycle wrapper.
class VjCrashDumpHandler {
public:
    static constexpr size_t kPcRingCapacity = 64u;

    VjCrashDumpHandler() = default;
    ~VjCrashDumpHandler();

    VjCrashDumpHandler(const VjCrashDumpHandler&) = delete;
    VjCrashDumpHandler& operator=(const VjCrashDumpHandler&) = delete;

    // Hot-path lock-free guest PC ring trace recorder
    void record_guest_pc(uint32_t pc) noexcept;
    void clear_pc_ring() noexcept;
    std::vector<uint32_t> snapshot_recent_pcs() const;

    // Update live diagnostic metadata mirrored into crash reports
    void set_runtime_metadata(
        std::string_view gpu_backend,
        std::string_view aspect_mode,
        std::string_view game_id,
        uint8_t game_revision,
        std::string_view build_tag
    );
    void set_last_guest_state(const GuestPpcCrashState& state) noexcept;
    void set_crash_output_directory(std::string_view dir_path);

    // Installs / removes native Windows SEH + Vectored Exception Handler (no-op state toggle on non-Win32).
    bool install_native_handler(bool use_vectored_handler = true) noexcept;
    void uninstall_native_handler() noexcept;
    bool is_native_handler_installed() const noexcept { return handler_installed_.load(std::memory_order_acquire); }

    // Builds a CrashReportContext from current ring + metadata + exception info.
    CrashReportContext build_context(
        uint32_t native_exception_code,
        uint64_t native_fault_ip,
        uint64_t native_fault_addr,
        bool is_write_violation,
        std::string_view note = {}
    ) const;

    // Human-readable Windows SEH exception code name
    static const char* exception_code_name(uint32_t code) noexcept;

    // Redacts Windows drive paths, UNC shares, POSIX user home paths, and proprietary disc/asset filenames.
    static std::string sanitize_diagnostic_text(std::string_view raw_text);

    // Formats a sanitized, zero-copyright plain-text crash report.
    static std::string format_crash_report_text(const CrashReportContext& ctx);

    // Writes the sanitized crash report to a .txt file on disk.
    static bool write_crash_report_file(
        const std::string& output_path,
        const CrashReportContext& ctx,
        std::string& out_err
    );

private:
    std::array<std::atomic<uint32_t>, kPcRingCapacity> pc_ring_{};
    std::atomic<uint64_t>                              pc_write_count_{0ull};

    GuestPpcCrashState last_ppc_{};
    std::string        gpu_backend_      = "Unknown";
    std::string        aspect_mode_      = "16:9";
    std::string        game_id_          = "GVFJ08";
    uint8_t            game_revision_    = 0u;
    std::string        build_tag_        = "vj-recomp-dev";
    std::string        output_dir_       = "logs";

    std::atomic<bool>  handler_installed_{false};
    void*              veh_handle_       = nullptr;
    void*              prev_seh_filter_  = nullptr;
};

} // namespace vj::runtime
