#include "l10n/vj_l10n_memory_text_scanner.hpp"

#include <algorithm>
#include <cctype>

namespace vj::l10n {

VjL10nMemoryTextScanner::VjL10nMemoryTextScanner(const MemTextScanConfig& cfg) noexcept
    : cfg_(cfg) {
    if (cfg_.max_scan_bytes == 0u) {
        cfg_.max_scan_bytes = 512u;
    }
}

void VjL10nMemoryTextScanner::set_config(const MemTextScanConfig& cfg) noexcept {
    cfg_ = cfg;
    if (cfg_.max_scan_bytes == 0u) {
        cfg_.max_scan_bytes = 512u;
    }
}

std::string VjL10nMemoryTextScanner::normalize_ascii_upper_collapsed(std::string_view text) {
    std::string up;
    up.reserve(text.size());
    bool prev_sp = false;
    for (unsigned char c : text) {
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            if (!up.empty() && !prev_sp) {
                up.push_back(' ');
                prev_sp = true;
            }
        } else {
            up.push_back(static_cast<char>(std::toupper(c)));
            prev_sp = false;
        }
    }
    if (!up.empty() && up.back() == ' ') {
        up.pop_back();
    }
    return up;
}

bool VjL10nMemoryTextScanner::is_stylized_art_skip_text(std::string_view plain_text) {
    const std::string up = normalize_ascii_upper_collapsed(plain_text);
    if (up.empty()) {
        return false;
    }

    return up == "NEW GAME" || up == "LOAD GAME" || up == "OPTION" || up == "OPTIONS" ||
           up == "VIEW MOVIE" || up == "KIDS" || up == "ADULT" || up == "SWEET" ||
           up == "SWEET MODE" || up == "V-RATED" || up == "@-RATED" || up == "ULTRA V-RATED" ||
           up == "CAPCOM" || up == "CAPCOM LOGO" || up == "PRESS START" ||
           up == "PRESS START BUTTON" || up == "TITLE_LOGO" || up == "VIEWTIFUL JOE" ||
           up == "VIEWTIFUL!" || up == "AWESOME!" || up == "COOL!" || up == "AMAZING!" ||
           up == "GOOD!" || up == "HENSHIN!" || up == "HENSHIN-A-GO-GO!";
}

MemTextScanResult VjL10nMemoryTextScanner::scan_and_forward(
    const vj::runtime::Memory& mem,
    uint32_t guest_vaddr
) {
    ++stats_.total_scans;
    MemTextScanResult res{};
    res.guest_vaddr = guest_vaddr;

    if (guest_vaddr == 0u) {
        res.status = MemTextScanStatus::NullPointer;
        ++stats_.rejected_pointers;
        return res;
    }

    if (vj::runtime::Memory::is_mmio_addr(guest_vaddr) ||
        vj::runtime::Memory::is_fifo_addr(guest_vaddr) ||
        !mem.is_valid_range(guest_vaddr, 1u)) {
        res.status = MemTextScanStatus::InvalidRange;
        ++stats_.rejected_pointers;
        return res;
    }

    std::vector<uint8_t> raw_bytes;
    raw_bytes.reserve(std::min<size_t>(cfg_.max_scan_bytes + 1u, 1024u));

    bool found_null = false;
    for (size_t offset = 0u; offset < cfg_.max_scan_bytes; ++offset) {
        const uint32_t va = guest_vaddr + static_cast<uint32_t>(offset);
        if (va < guest_vaddr || !mem.is_valid_range(va, 1u)) {
            break;
        }
        const uint8_t b = mem.read_u8(va);
        if (b == 0u) {
            found_null = true;
            break;
        }
        raw_bytes.push_back(b);
    }

    res.raw_byte_count = raw_bytes.size();
    res.null_terminated = found_null;
    res.truncated = (!found_null && raw_bytes.size() == cfg_.max_scan_bytes);

    if (raw_bytes.empty()) {
        res.status = MemTextScanStatus::EmptyString;
        return res;
    }

    if (found_null) {
        raw_bytes.push_back(uint8_t{0});
    }

    res.sanitized = sanitizer_.sanitize_raw_bytes(raw_bytes);

    if (res.truncated) {
        ++stats_.truncated_scans;
        if (cfg_.reject_unterminated) {
            res.status = MemTextScanStatus::TruncatedAtMaxLen;
            return res;
        }
    }

    if (cfg_.enforce_stylized_art_skip &&
        is_stylized_art_skip_text(res.sanitized.full_plain_text)) {
        res.status = MemTextScanStatus::SkippedStylizedArt;
        res.skipped_stylized_art = true;
        ++stats_.stylized_art_skipped;
        return res;
    }

    res.status = res.truncated ? MemTextScanStatus::TruncatedAtMaxLen : MemTextScanStatus::Ok;
    if (on_forward_) {
        on_forward_(res);
        res.forwarded_to_overlay = true;
        ++stats_.forwarded_count;
    }
    return res;
}

std::vector<MemTextScanResult> VjL10nMemoryTextScanner::scan_pointer_table(
    const vj::runtime::Memory& mem,
    std::span<const uint32_t> guest_vaddrs
) {
    std::vector<MemTextScanResult> results;
    results.reserve(guest_vaddrs.size());
    for (uint32_t va : guest_vaddrs) {
        results.push_back(scan_and_forward(mem, va));
    }
    return results;
}

} // namespace vj::l10n
