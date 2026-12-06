#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Production Host Wiring:
// Lifecycle Watchdog Supervisor + Real-Time Frame/GX Telemetry +
// 776B Big-Endian PowerPC OSContext DSI Fault Capture + PII-Safe Crash Guard
// Standalone C++20, zero <windows.h> dependency, MSVC /W4 clean.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "vj_host_lifecycle_supervisor.hpp"
#include "vj_mem_arena_mmu_guard.hpp"

namespace vj::runtime {

inline constexpr std::size_t kProdOsContextBytes    = 776u; // 0x308 bytes Dolphin OSContext
inline constexpr uint16_t    kProdOsCtxStateFpSaved = 0x0001u;
inline constexpr uint16_t    kProdOsCtxStateHasPs   = 0x0002u;

enum class ProdPpcFaultVector : uint8_t {
    SystemReset       = 0u,
    MachineCheck      = 1u,
    Dsi               = 2u,
    Isi               = 3u,
    ExternalInterrupt = 4u,
    Alignment         = 5u,
    Program           = 6u,
    FpUnavailable     = 7u,
    Decrementer       = 8u,
    SystemCall        = 9u
};

struct ProdTelemetryCrashConfig {
    std::string build_sha            = "vj-recomp-prod";
    std::string game_id              = "GVFJ08";
    std::string gpu_backend          = "D3D12/Vulkan";
    std::size_t telemetry_ring_limit = 240u;
    uint64_t    watchdog_timeout_ms  = 3000ull;
};

struct ProdFrameGxSample {
    uint64_t frame_index   = 0ull;
    double   frame_ms      = 16.6667;
    double   cpu_ms        = 4.0;
    uint32_t gx_draw_calls = 0u;
    uint32_t gx_fifo_bytes = 0u;
};

struct ProdTelemetrySummary {
    uint64_t total_frames     = 0ull;
    std::size_t window_frames = 0u;
    double   avg_frame_ms     = 0.0;
    double   p95_frame_ms     = 0.0;
    double   peak_frame_ms    = 0.0;
    uint64_t total_draw_calls = 0ull;
    uint64_t total_fifo_bytes = 0ull;
};

struct ProdPpcRegisterFrame {
    std::array<uint32_t, 32> gpr{};
    uint32_t cr    = 0u;
    uint32_t lr    = 0u;
    uint32_t ctr   = 0u;
    uint32_t xer   = 0u;
    std::array<double, 32> fpr{};
    uint32_t fpscr = 0u;
    uint32_t srr0  = 0u;
    uint32_t srr1  = 0u;
    uint16_t mode  = 0u;
    uint16_t state = static_cast<uint16_t>(kProdOsCtxStateFpSaved | kProdOsCtxStateHasPs);
    std::array<uint32_t, 8> gqr{};
    std::array<double, 32> psf{};
};

struct ProdDsiFaultEvent {
    ProdPpcFaultVector fault_vector       = ProdPpcFaultVector::Dsi;
    uint32_t           fault_pc           = 0u;
    uint32_t           dar                = 0u;
    uint32_t           dsisr              = 0u;
    bool               is_write_violation = false;
    std::string        raw_note{};
    std::string        raw_extra_log{};
};

struct ProdPiiScrubReport {
    std::string scrubbed_text{};
    uint32_t    redaction_count = 0u;
    bool        pii_clean       = true;
};

struct ProdCrashBundle {
    bool                                        ok                    = false;
    bool                                        os_context_saved      = false;
    bool                                        pii_clean             = false;
    uint32_t                                    total_redactions      = 0u;
    ProdPpcFaultVector                          fault_vector          = ProdPpcFaultVector::Dsi;
    MemGuardRegion                              fault_region          = MemGuardRegion::Unmapped;
    uint32_t                                    fault_pc              = 0u;
    uint32_t                                    dar                   = 0u;
    uint32_t                                    dsisr                 = 0u;
    std::array<uint8_t, kProdOsContextBytes>    os_context_be{};
    ProdTelemetrySummary                        telemetry_summary{};
    std::string                                 sanitized_text_report{};
    std::string                                 sanitized_json_bundle{};
    std::string                                 error_message{};
};

class VjProdTelemetryCrashGuard {
public:
    explicit VjProdTelemetryCrashGuard(ProdTelemetryCrashConfig cfg = ProdTelemetryCrashConfig{});

    void reset();

    [[nodiscard]] const ProdTelemetryCrashConfig& config() const noexcept { return cfg_; }

    // ---- Lifecycle & Watchdog Hang Supervisor ----
    bool transition_state(HostLifeState next_state) noexcept;
    [[nodiscard]] HostLifeState lifecycle_state() const noexcept { return state_; }
    void set_watchdog_callback(HostLifeWatchdogCb cb) { watchdog_cb_ = std::move(cb); }

    bool record_frame_telemetry(const ProdFrameGxSample& sample);
    bool step_watchdog_ms(uint64_t dt_ms);

    [[nodiscard]] bool is_watchdog_tripped() const noexcept { return watchdog_tripped_; }
    [[nodiscard]] uint64_t watchdog_trip_count() const noexcept { return watchdog_trips_; }
    [[nodiscard]] uint64_t stalled_ms() const noexcept { return stalled_ms_; }
    [[nodiscard]] ProdTelemetrySummary telemetry_summary() const;

    // ---- 776B Big-Endian PowerPC OSContext Serialization ----
    [[nodiscard]] static bool save_os_context_be(
        const ProdPpcRegisterFrame& frame,
        std::span<uint8_t> dst_be
    ) noexcept;
    [[nodiscard]] static bool load_os_context_be(
        std::span<const uint8_t> src_be,
        ProdPpcRegisterFrame& out_frame
    ) noexcept;
    [[nodiscard]] static MemGuardRegion classify_mem_region(uint32_t vaddr) noexcept;
    [[nodiscard]] static std::string_view fault_vector_name(ProdPpcFaultVector vec) noexcept;

    // ---- PII & Windows Drive-Letter Scrubber ----
    [[nodiscard]] static ProdPiiScrubReport scrub_pii_text(std::string_view raw_text);
    [[nodiscard]] static bool contains_unredacted_pii(std::string_view text) noexcept;

    // ---- DSI / Exception Fault Capture & Bundle Emission ----
    [[nodiscard]] ProdCrashBundle capture_fault_and_build_bundle(
        const ProdDsiFaultEvent& fault_ev,
        const ProdPpcRegisterFrame& live_regs
    );

    // Writes sanitized JSON and text reports to disk, explicitly closing streams before returning.
    [[nodiscard]] bool write_crash_bundle_files(
        const std::filesystem::path& output_dir,
        std::string_view stem,
        const ProdCrashBundle& bundle,
        std::filesystem::path& out_json_path,
        std::filesystem::path& out_text_path,
        std::string& out_err
    ) const;

    [[nodiscard]] uint64_t captured_fault_count() const noexcept { return captured_faults_; }

private:
    static void write_be16(uint8_t* dst, uint16_t v) noexcept;
    static void write_be32(uint8_t* dst, uint32_t v) noexcept;
    static void write_be64(uint8_t* dst, uint64_t v) noexcept;
    static uint16_t read_be16(const uint8_t* src) noexcept;
    static uint32_t read_be32(const uint8_t* src) noexcept;
    static uint64_t read_be64(const uint8_t* src) noexcept;
    static std::string hex_u32(uint32_t v);
    static std::string json_escape(std::string_view s);

    ProdTelemetryCrashConfig       cfg_{};
    HostLifeState                  state_             = HostLifeState::Unloaded;
    uint64_t                       stalled_ms_        = 0ull;
    uint64_t                       last_frame_index_  = 0ull;
    bool                           watchdog_tripped_  = false;
    uint64_t                       watchdog_trips_    = 0ull;
    uint64_t                       total_frames_      = 0ull;
    uint64_t                       total_draw_calls_  = 0ull;
    uint64_t                       total_fifo_bytes_  = 0ull;
    uint64_t                       captured_faults_   = 0ull;
    HostLifeWatchdogCb             watchdog_cb_{};
    std::deque<ProdFrameGxSample>  telemetry_ring_{};
};

} // namespace vj::runtime
