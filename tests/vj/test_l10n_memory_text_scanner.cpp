#include "l10n/vj_l10n_memory_text_scanner.hpp"

#include <array>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_pass_count = 0;
int g_fail_count = 0;

void check_impl(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_pass_count;
    } else {
        ++g_fail_count;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check_impl(static_cast<bool>(expr), #expr, __LINE__)

} // namespace

int main() {
    using namespace vj::l10n;
    using namespace vj::runtime;

    Memory mem;
    mem.reset();

    MemTextScanConfig cfg{};
    cfg.max_scan_bytes = 32u;
    cfg.enforce_stylized_art_skip = true;
    cfg.reject_unterminated = false;

    VjL10nMemoryTextScanner scanner(cfg);

    std::vector<std::string> forwarded_plain;
    scanner.set_forward_callback([&forwarded_plain](const MemTextScanResult& r) {
        forwarded_plain.push_back(r.sanitized.full_plain_text);
    });

    // 1. Corrupted & out-of-range pointer guards (null, unmapped, MMIO, FIFO)
    const MemTextScanResult r_null = scanner.scan_and_forward(mem, 0u);
    VJ_CHECK(r_null.status == MemTextScanStatus::NullPointer);
    VJ_CHECK(!r_null.forwarded_to_overlay);

    const MemTextScanResult r_bad = scanner.scan_and_forward(mem, 0x12345678u);
    VJ_CHECK(r_bad.status == MemTextScanStatus::InvalidRange);
    VJ_CHECK(!r_bad.forwarded_to_overlay);

    const MemTextScanResult r_mmio = scanner.scan_and_forward(mem, kGcMmioBase + 0x10u);
    VJ_CHECK(r_mmio.status == MemTextScanStatus::InvalidRange);
    VJ_CHECK(!r_mmio.forwarded_to_overlay);

    const MemTextScanResult r_fifo = scanner.scan_and_forward(mem, kGcFifoAddr);
    VJ_CHECK(r_fifo.status == MemTextScanStatus::InvalidRange);
    VJ_CHECK(!r_fifo.forwarded_to_overlay);

    // 2. Empty string handling
    const uint32_t empty_va = kGcRamBase + 0x00100000u;
    VJ_CHECK(mem.write_u8(empty_va, 0u));
    const MemTextScanResult r_empty = scanner.scan_and_forward(mem, empty_va);
    VJ_CHECK(r_empty.status == MemTextScanStatus::EmptyString);
    VJ_CHECK(!r_empty.forwarded_to_overlay);

    // 3. DEC-022 StylizedArtSkip protection for PRESS START & SWEET MODE (case/space insensitive)
    const uint32_t ps_va = kGcRamBase + 0x00100100u;
    const std::string ps_txt = "  press   start  ";
    VJ_CHECK(mem.write_bytes(ps_va, ps_txt.data(), ps_txt.size() + 1u));
    const MemTextScanResult r_ps = scanner.scan_and_forward(mem, ps_va);
    VJ_CHECK(r_ps.status == MemTextScanStatus::SkippedStylizedArt);
    VJ_CHECK(r_ps.skipped_stylized_art);
    VJ_CHECK(!r_ps.forwarded_to_overlay);

    const uint32_t sm_va = kGcRamBase + 0x00100200u;
    const std::string sm_txt = "SWEET MODE";
    VJ_CHECK(mem.write_bytes(sm_va, sm_txt.data(), sm_txt.size() + 1u));
    const MemTextScanResult r_sm = scanner.scan_and_forward(mem, sm_va);
    VJ_CHECK(r_sm.status == MemTextScanStatus::SkippedStylizedArt);
    VJ_CHECK(r_sm.skipped_stylized_art);
    VJ_CHECK(!r_sm.forwarded_to_overlay);
    VJ_CHECK(forwarded_plain.empty());

    // 4. Normal ASCII dialogue + inline <04> page split extraction & overlay forwarding
    const uint32_t dlg_va = kGcRamBase + 0x00100300u;
    const std::vector<uint8_t> dlg_bytes = {
        'H', 'e', 'l', 'l', 'o', 0x04u, 'J', 'o', 'e', 0x00u
    };
    VJ_CHECK(mem.write_bytes(dlg_va, dlg_bytes.data(), dlg_bytes.size()));
    const MemTextScanResult r_dlg = scanner.scan_and_forward(mem, dlg_va);
    VJ_CHECK(r_dlg.status == MemTextScanStatus::Ok);
    VJ_CHECK(r_dlg.null_terminated);
    VJ_CHECK(!r_dlg.truncated);
    VJ_CHECK(r_dlg.forwarded_to_overlay);
    VJ_CHECK(r_dlg.sanitized.pages.size() == 2u);
    VJ_CHECK(forwarded_plain.size() == 1u);

    // 5. Shift-JIS double-byte buffer extraction (0x82 0xA0 = 'あ', 0x82 0xA2 = 'い')
    const uint32_t sjis_va = kGcRamBase + 0x00100400u;
    const std::vector<uint8_t> sjis_bytes = { 0x82u, 0xA0u, 0x82u, 0xA2u, 0x00u };
    VJ_CHECK(mem.write_bytes(sjis_va, sjis_bytes.data(), sjis_bytes.size()));
    const MemTextScanResult r_sjis = scanner.scan_and_forward(mem, sjis_va);
    VJ_CHECK(r_sjis.status == MemTextScanStatus::Ok);
    VJ_CHECK(r_sjis.null_terminated);
    VJ_CHECK(r_sjis.sanitized.double_byte_sjis_count == 2u);
    VJ_CHECK(r_sjis.forwarded_to_overlay);

    // 6. Max-length clamping on unterminated buffer (48 bytes > max_scan_bytes=32)
    const uint32_t long_va = kGcRamBase + 0x00100500u;
    std::vector<uint8_t> long_bytes(48u, static_cast<uint8_t>('A'));
    VJ_CHECK(mem.write_bytes(long_va, long_bytes.data(), long_bytes.size()));
    const MemTextScanResult r_long = scanner.scan_and_forward(mem, long_va);
    VJ_CHECK(r_long.status == MemTextScanStatus::TruncatedAtMaxLen);
    VJ_CHECK(!r_long.null_terminated);
    VJ_CHECK(r_long.truncated);
    VJ_CHECK(r_long.raw_byte_count == 32u);
    VJ_CHECK(r_long.forwarded_to_overlay);

    // 7. Reject-unterminated mode suppresses forwarding of unterminated buffers
    cfg.reject_unterminated = true;
    scanner.set_config(cfg);
    const MemTextScanResult r_long_rej = scanner.scan_and_forward(mem, long_va);
    VJ_CHECK(r_long_rej.status == MemTextScanStatus::TruncatedAtMaxLen);
    VJ_CHECK(!r_long_rej.forwarded_to_overlay);

    // 8. Pointer table batch scan & telemetry verification
    const std::array<uint32_t, 3u> ptrs = { ps_va, dlg_va, 0u };
    const auto batch = scanner.scan_pointer_table(mem, ptrs);
    VJ_CHECK(batch.size() == 3u);
    VJ_CHECK(batch[0].status == MemTextScanStatus::SkippedStylizedArt);
    VJ_CHECK(batch[1].status == MemTextScanStatus::Ok);
    VJ_CHECK(batch[2].status == MemTextScanStatus::NullPointer);

    const MemTextScannerStats st = scanner.stats();
    VJ_CHECK(st.rejected_pointers == 5ull);
    VJ_CHECK(st.stylized_art_skipped == 3ull);
    VJ_CHECK(st.truncated_scans == 2ull);
    VJ_CHECK(st.forwarded_count == 4ull);

    std::cout << "test_l10n_memory_text_scanner: " << g_pass_count
              << " passed, " << g_fail_count << " failed.\n";
    return (g_fail_count == 0) ? 0 : 1;
}
