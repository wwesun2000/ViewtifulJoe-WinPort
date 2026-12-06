#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Guest MEM1 Shift-JIS Live Text Scanner &
// DEC-022 StylizedArtSkip Guard
// Safely reads null-terminated Shift-JIS / ASCII dialogue buffers from guest
// vj::runtime::Memory, normalizes via VjGcTextHookSanitizer, and enforces
// DEC-022 StylizedArtSkip exclusion before forwarding to overlay sinks.
// Standalone C++20, zero <windows.h> dependency.
// ============================================================================

#include "l10n/vj_gc_text_hook_sanitizer.hpp"
#include "runtime/vj_ppc_runtime.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vj::l10n {

enum class MemTextScanStatus : uint8_t {
    Ok                 = 0u,
    NullPointer        = 1u,
    InvalidRange       = 2u,
    EmptyString        = 3u,
    TruncatedAtMaxLen  = 4u,
    SkippedStylizedArt = 5u
};

struct MemTextScanConfig {
    size_t max_scan_bytes            = 512u;
    bool   enforce_stylized_art_skip = true;  // DEC-022 default
    bool   reject_unterminated       = false; // When true, non-null-terminated buffers are not forwarded
};

struct MemTextScanResult {
    MemTextScanStatus    status               = MemTextScanStatus::EmptyString;
    uint32_t             guest_vaddr          = 0u;
    size_t               raw_byte_count       = 0u;
    bool                 null_terminated      = false;
    bool                 truncated            = false;
    bool                 skipped_stylized_art = false;
    bool                 forwarded_to_overlay = false;
    GcHookSanitizeResult sanitized{};
};

struct MemTextScannerStats {
    uint64_t total_scans          = 0ull;
    uint64_t rejected_pointers    = 0ull;
    uint64_t truncated_scans      = 0ull;
    uint64_t stylized_art_skipped = 0ull;
    uint64_t forwarded_count      = 0ull;
};

using MemTextOverlayForwardFn = std::function<void(const MemTextScanResult&)>;

class VjL10nMemoryTextScanner {
public:
    explicit VjL10nMemoryTextScanner(const MemTextScanConfig& cfg = MemTextScanConfig{}) noexcept;

    void set_config(const MemTextScanConfig& cfg) noexcept;
    [[nodiscard]] const MemTextScanConfig& config() const noexcept { return cfg_; }

    void set_forward_callback(MemTextOverlayForwardFn cb) { on_forward_ = std::move(cb); }
    void clear_forward_callback() noexcept { on_forward_ = {}; }
    void reset_stats() noexcept { stats_ = MemTextScannerStats{}; }

    // DEC-022 StylizedArtSkip classifier (protects PRESS START, SWEET MODE, title/logo art, etc.).
    [[nodiscard]] static bool is_stylized_art_skip_text(std::string_view plain_text);

    // Safely scans guest MEM1 memory at guest_vaddr, sanitizes Shift-JIS/ASCII + inline
    // control codes, enforces DEC-022 StylizedArtSkip, and forwards qualifying text to overlay.
    [[nodiscard]] MemTextScanResult scan_and_forward(
        const vj::runtime::Memory& mem,
        uint32_t guest_vaddr
    );

    // Batch-scans a list of guest pointers.
    [[nodiscard]] std::vector<MemTextScanResult> scan_pointer_table(
        const vj::runtime::Memory& mem,
        std::span<const uint32_t> guest_vaddrs
    );

    [[nodiscard]] const MemTextScannerStats& stats() const noexcept { return stats_; }

private:
    static std::string normalize_ascii_upper_collapsed(std::string_view text);

    MemTextScanConfig       cfg_{};
    VjGcTextHookSanitizer   sanitizer_{};
    MemTextOverlayForwardFn on_forward_{};
    MemTextScannerStats     stats_{};
};

} // namespace vj::l10n
