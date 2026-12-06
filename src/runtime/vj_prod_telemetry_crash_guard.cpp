#include "vj_prod_telemetry_crash_guard.hpp"

#include <algorithm>
#include <bit>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <system_error>

namespace vj::runtime {

namespace {

bool is_ascii_alpha(char c) noexcept {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

bool is_path_token_char(char c) noexcept {
    const unsigned char uc = static_cast<unsigned char>(c);
    if (uc <= 0x20u || uc >= 0x7Fu) {
        return false;
    }
    return c != '"' && c != '\'' && c != ',' && c != ';' && c != ')' && c != ']' && c != '}' && c != '<' && c != '>';
}

bool is_email_char(char c) noexcept {
    return (c >= 'A' && c <= 'Z') ||
           (c >= 'a' && c <= 'z') ||
           (c >= '0' && c <= '9') ||
           c == '.' || c == '_' || c == '%' || c == '+' || c == '-';
}

} // namespace

VjProdTelemetryCrashGuard::VjProdTelemetryCrashGuard(ProdTelemetryCrashConfig cfg)
    : cfg_(std::move(cfg)) {
    reset();
}

void VjProdTelemetryCrashGuard::reset() {
    state_            = HostLifeState::Unloaded;
    stalled_ms_       = 0ull;
    last_frame_index_ = 0ull;
    watchdog_tripped_ = false;
    watchdog_trips_   = 0ull;
    total_frames_     = 0ull;
    total_draw_calls_ = 0ull;
    total_fifo_bytes_ = 0ull;
    captured_faults_  = 0ull;
    telemetry_ring_.clear();
}

bool VjProdTelemetryCrashGuard::transition_state(HostLifeState next_state) noexcept {
    if (state_ == next_state) {
        return true;
    }
    bool valid = false;
    switch (state_) {
        case HostLifeState::Unloaded:
            valid = (next_state == HostLifeState::Probing || next_state == HostLifeState::Shutdown);
            break;
        case HostLifeState::Probing:
            valid = (next_state == HostLifeState::Booted || next_state == HostLifeState::Shutdown);
            break;
        case HostLifeState::Booted:
            valid = (next_state == HostLifeState::Running || next_state == HostLifeState::Shutdown);
            break;
        case HostLifeState::Running:
            valid = (next_state == HostLifeState::Paused ||
                     next_state == HostLifeState::Resetting ||
                     next_state == HostLifeState::Shutdown);
            break;
        case HostLifeState::Paused:
            valid = (next_state == HostLifeState::Running ||
                     next_state == HostLifeState::Resetting ||
                     next_state == HostLifeState::Shutdown);
            break;
        case HostLifeState::Resetting:
            valid = (next_state == HostLifeState::Booted || next_state == HostLifeState::Shutdown);
            break;
        case HostLifeState::Shutdown:
            valid = false;
            break;
    }
    if (!valid) {
        return false;
    }
    state_ = next_state;
    if (state_ == HostLifeState::Running) {
        stalled_ms_       = 0ull;
        watchdog_tripped_ = false;
    }
    return true;
}

bool VjProdTelemetryCrashGuard::record_frame_telemetry(const ProdFrameGxSample& sample) {
    if (state_ != HostLifeState::Running) {
        return false;
    }
    ++total_frames_;
    total_draw_calls_ += static_cast<uint64_t>(sample.gx_draw_calls);
    total_fifo_bytes_ += static_cast<uint64_t>(sample.gx_fifo_bytes);
    last_frame_index_  = sample.frame_index;
    stalled_ms_        = 0ull;
    watchdog_tripped_  = false;

    telemetry_ring_.push_back(sample);
    const std::size_t limit = (std::max)(cfg_.telemetry_ring_limit, std::size_t{1u});
    while (telemetry_ring_.size() > limit) {
        telemetry_ring_.pop_front();
    }
    return true;
}

bool VjProdTelemetryCrashGuard::step_watchdog_ms(uint64_t dt_ms) {
    if (state_ != HostLifeState::Running) {
        return false;
    }
    stalled_ms_ += dt_ms;
    if (!watchdog_tripped_ && stalled_ms_ >= cfg_.watchdog_timeout_ms) {
        watchdog_tripped_ = true;
        ++watchdog_trips_;
        if (watchdog_cb_) {
            HostLifeWatchdogEvent ev{};
            ev.stalled_ms       = stalled_ms_;
            ev.last_frame_index = last_frame_index_;
            ev.trip_count       = watchdog_trips_;
            watchdog_cb_(ev);
        }
        return true;
    }
    return false;
}

ProdTelemetrySummary VjProdTelemetryCrashGuard::telemetry_summary() const {
    ProdTelemetrySummary out{};
    out.total_frames     = total_frames_;
    out.window_frames    = telemetry_ring_.size();
    out.total_draw_calls = total_draw_calls_;
    out.total_fifo_bytes = total_fifo_bytes_;
    if (telemetry_ring_.empty()) {
        return out;
    }

    std::vector<double> times{};
    times.reserve(telemetry_ring_.size());
    double sum = 0.0;
    double peak = 0.0;
    for (const auto& s : telemetry_ring_) {
        times.push_back(s.frame_ms);
        sum += s.frame_ms;
        peak = (std::max)(peak, s.frame_ms);
    }
    std::sort(times.begin(), times.end());
    const std::size_t p95_idx = (std::min)(
        times.size() - 1u,
        static_cast<std::size_t>((times.size() * 95u) / 100u)
    );
    out.avg_frame_ms  = sum / static_cast<double>(times.size());
    out.p95_frame_ms  = times[p95_idx];
    out.peak_frame_ms = peak;
    return out;
}

void VjProdTelemetryCrashGuard::write_be16(uint8_t* dst, uint16_t v) noexcept {
    dst[0] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
    dst[1] = static_cast<uint8_t>(v & 0xFFu);
}

void VjProdTelemetryCrashGuard::write_be32(uint8_t* dst, uint32_t v) noexcept {
    dst[0] = static_cast<uint8_t>((v >> 24u) & 0xFFu);
    dst[1] = static_cast<uint8_t>((v >> 16u) & 0xFFu);
    dst[2] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
    dst[3] = static_cast<uint8_t>(v & 0xFFu);
}

void VjProdTelemetryCrashGuard::write_be64(uint8_t* dst, uint64_t v) noexcept {
    for (int i = 0; i < 8; ++i) {
        dst[i] = static_cast<uint8_t>((v >> static_cast<unsigned>(56 - i * 8)) & 0xFFull);
    }
}

uint16_t VjProdTelemetryCrashGuard::read_be16(const uint8_t* src) noexcept {
    return static_cast<uint16_t>((static_cast<uint16_t>(src[0]) << 8u) | static_cast<uint16_t>(src[1]));
}

uint32_t VjProdTelemetryCrashGuard::read_be32(const uint8_t* src) noexcept {
    return (static_cast<uint32_t>(src[0]) << 24u) |
           (static_cast<uint32_t>(src[1]) << 16u) |
           (static_cast<uint32_t>(src[2]) << 8u) |
           static_cast<uint32_t>(src[3]);
}

uint64_t VjProdTelemetryCrashGuard::read_be64(const uint8_t* src) noexcept {
    uint64_t v = 0ull;
    for (int i = 0; i < 8; ++i) {
        v = (v << 8u) | static_cast<uint64_t>(src[i]);
    }
    return v;
}

bool VjProdTelemetryCrashGuard::save_os_context_be(
    const ProdPpcRegisterFrame& frame,
    std::span<uint8_t> dst_be
) noexcept {
    if (dst_be.size() < kProdOsContextBytes) {
        return false;
    }
    std::fill(dst_be.begin(), dst_be.begin() + static_cast<std::ptrdiff_t>(kProdOsContextBytes), uint8_t{0u});

    // 0x000..0x07F: GPR[0..31]
    for (std::size_t i = 0u; i < 32u; ++i) {
        write_be32(dst_be.data() + (i * 4u), frame.gpr[i]);
    }
    // 0x080..0x08F: CR, LR, CTR, XER
    write_be32(dst_be.data() + 0x080u, frame.cr);
    write_be32(dst_be.data() + 0x084u, frame.lr);
    write_be32(dst_be.data() + 0x088u, frame.ctr);
    write_be32(dst_be.data() + 0x08Cu, frame.xer);
    // 0x090..0x18F: FPR[0..31]
    for (std::size_t i = 0u; i < 32u; ++i) {
        write_be64(dst_be.data() + 0x090u + (i * 8u), std::bit_cast<uint64_t>(frame.fpr[i]));
    }
    // 0x190..0x197: FPSCR pad + FPSCR
    write_be32(dst_be.data() + 0x194u, frame.fpscr);
    // 0x198..0x19F: SRR0, SRR1
    write_be32(dst_be.data() + 0x198u, frame.srr0);
    write_be32(dst_be.data() + 0x19Cu, frame.srr1);
    // 0x1A0..0x1A3: mode, state
    write_be16(dst_be.data() + 0x1A0u, frame.mode);
    write_be16(dst_be.data() + 0x1A2u, frame.state);
    // 0x1A4..0x1C3: GQR[0..7]
    for (std::size_t i = 0u; i < 8u; ++i) {
        write_be32(dst_be.data() + 0x1A4u + (i * 4u), frame.gqr[i]);
    }
    // 0x1C8..0x2C7: PSF[0..31]
    for (std::size_t i = 0u; i < 32u; ++i) {
        write_be64(dst_be.data() + 0x1C8u + (i * 8u), std::bit_cast<uint64_t>(frame.psf[i]));
    }
    return true;
}

bool VjProdTelemetryCrashGuard::load_os_context_be(
    std::span<const uint8_t> src_be,
    ProdPpcRegisterFrame& out_frame
) noexcept {
    if (src_be.size() < kProdOsContextBytes) {
        return false;
    }
    ProdPpcRegisterFrame f{};
    for (std::size_t i = 0u; i < 32u; ++i) {
        f.gpr[i] = read_be32(src_be.data() + (i * 4u));
    }
    f.cr  = read_be32(src_be.data() + 0x080u);
    f.lr  = read_be32(src_be.data() + 0x084u);
    f.ctr = read_be32(src_be.data() + 0x088u);
    f.xer = read_be32(src_be.data() + 0x08Cu);
    for (std::size_t i = 0u; i < 32u; ++i) {
        f.fpr[i] = std::bit_cast<double>(read_be64(src_be.data() + 0x090u + (i * 8u)));
    }
    f.fpscr = read_be32(src_be.data() + 0x194u);
    f.srr0  = read_be32(src_be.data() + 0x198u);
    f.srr1  = read_be32(src_be.data() + 0x19Cu);
    f.mode  = read_be16(src_be.data() + 0x1A0u);
    f.state = read_be16(src_be.data() + 0x1A2u);
    for (std::size_t i = 0u; i < 8u; ++i) {
        f.gqr[i] = read_be32(src_be.data() + 0x1A4u + (i * 4u));
    }
    for (std::size_t i = 0u; i < 32u; ++i) {
        f.psf[i] = std::bit_cast<double>(read_be64(src_be.data() + 0x1C8u + (i * 8u)));
    }
    out_frame = f;
    return true;
}

MemGuardRegion VjProdTelemetryCrashGuard::classify_mem_region(uint32_t vaddr) noexcept {
    if (vaddr >= kMemGuardCachedBase && vaddr < (kMemGuardCachedBase + kMemGuardMem1Size)) {
        return MemGuardRegion::Mem1Cached;
    }
    if (vaddr >= kMemGuardUncachedBase && vaddr < (kMemGuardUncachedBase + kMemGuardMem1Size)) {
        return MemGuardRegion::Mem1Uncached;
    }
    if (vaddr >= kMemGuardAramBase && vaddr < (kMemGuardAramBase + kMemGuardAramSize)) {
        return MemGuardRegion::Aram;
    }
    if (vaddr >= kMemGuardLockedL1Base && vaddr < (kMemGuardLockedL1Base + kMemGuardLockedL1Size)) {
        return MemGuardRegion::LockedL1Cache;
    }
    return MemGuardRegion::Unmapped;
}

std::string_view VjProdTelemetryCrashGuard::fault_vector_name(ProdPpcFaultVector vec) noexcept {
    switch (vec) {
        case ProdPpcFaultVector::SystemReset:       return "SystemReset";
        case ProdPpcFaultVector::MachineCheck:      return "MachineCheck";
        case ProdPpcFaultVector::Dsi:               return "DSI";
        case ProdPpcFaultVector::Isi:               return "ISI";
        case ProdPpcFaultVector::ExternalInterrupt: return "ExternalInterrupt";
        case ProdPpcFaultVector::Alignment:         return "Alignment";
        case ProdPpcFaultVector::Program:           return "Program";
        case ProdPpcFaultVector::FpUnavailable:     return "FpUnavailable";
        case ProdPpcFaultVector::Decrementer:       return "Decrementer";
        case ProdPpcFaultVector::SystemCall:        return "SystemCall";
    }
    return "Unknown";
}

ProdPiiScrubReport VjProdTelemetryCrashGuard::scrub_pii_text(std::string_view raw_text) {
    ProdPiiScrubReport rep{};
    std::string out{};
    out.reserve(raw_text.size());

    std::size_t i = 0u;
    const std::size_t n = raw_text.size();
    while (i < n) {
        // 1. Windows drive-letter paths (ASCII alpha + colon + slash)
        if ((i + 2u) < n && is_ascii_alpha(raw_text[i]) && raw_text[i + 1u] == ':' &&
            (raw_text[i + 2u] == '\\' || raw_text[i + 2u] == '/')) {
            std::size_t j = i + 3u;
            while (j < n && is_path_token_char(raw_text[j])) {
                ++j;
            }
            out.append("<REDACTED_PATH>");
            ++rep.redaction_count;
            i = j;
            continue;
        }

        // 2. Windows UNC paths: \\server\share...
        if ((i + 2u) < n && raw_text[i] == '\\' && raw_text[i + 1u] == '\\' && is_path_token_char(raw_text[i + 2u])) {
            std::size_t j = i + 2u;
            while (j < n && is_path_token_char(raw_text[j])) {
                ++j;
            }
            out.append("<REDACTED_UNC>");
            ++rep.redaction_count;
            i = j;
            continue;
        }

        // 3. Unix/macOS user home paths: /Users/<name>/... or /home/<name>/...
        if ((raw_text.substr(i, 7u) == "/Users/" || raw_text.substr(i, 6u) == "/home/")) {
            std::size_t j = i + (raw_text[i + 1u] == 'U' ? 7u : 6u);
            while (j < n && is_path_token_char(raw_text[j])) {
                ++j;
            }
            out.append("<REDACTED_HOME>");
            ++rep.redaction_count;
            i = j;
            continue;
        }

        // 4. Email addresses: local@domain.tld
        if (is_email_char(raw_text[i])) {
            std::size_t j = i;
            while (j < n && is_email_char(raw_text[j])) {
                ++j;
            }
            if (j > i && j < n && raw_text[j] == '@') {
                std::size_t k = j + 1u;
                bool has_dot = false;
                while (k < n && is_email_char(raw_text[k])) {
                    if (raw_text[k] == '.') {
                        has_dot = true;
                    }
                    ++k;
                }
                if (has_dot && k > (j + 2u)) {
                    out.append("<REDACTED_EMAIL>");
                    ++rep.redaction_count;
                    i = k;
                    continue;
                }
            }
        }

        out.push_back(raw_text[i]);
        ++i;
    }

    rep.scrubbed_text = std::move(out);
    rep.pii_clean     = !contains_unredacted_pii(rep.scrubbed_text);
    return rep;
}

bool VjProdTelemetryCrashGuard::contains_unredacted_pii(std::string_view text) noexcept {
    const std::size_t n = text.size();
    for (std::size_t i = 0u; i < n; ++i) {
        if ((i + 2u) < n && is_ascii_alpha(text[i]) && text[i + 1u] == ':' &&
            (text[i + 2u] == '\\' || text[i + 2u] == '/')) {
            return true;
        }
        if ((i + 2u) < n && text[i] == '\\' && text[i + 1u] == '\\' && is_path_token_char(text[i + 2u])) {
            return true;
        }
        if (text.substr(i, 7u) == "/Users/" || text.substr(i, 6u) == "/home/") {
            return true;
        }
        if (text[i] == '@' && i > 0u && is_email_char(text[i - 1u])) {
            std::size_t k = i + 1u;
            bool has_dot = false;
            while (k < n && is_email_char(text[k])) {
                if (text[k] == '.') has_dot = true;
                ++k;
            }
            if (has_dot && k > (i + 2u)) {
                return true;
            }
        }
    }
    return false;
}

std::string VjProdTelemetryCrashGuard::hex_u32(uint32_t v) {
    char buf[16] = {};
    (void)std::snprintf(buf, sizeof(buf), "0x%08X", v);
    return std::string(buf);
}

std::string VjProdTelemetryCrashGuard::json_escape(std::string_view s) {
    std::string out{};
    out.reserve(s.size() + 8u);
    for (const char c : s) {
        switch (c) {
            case '"':  out.append("\\\""); break;
            case '\\': out.append("\\\\"); break;
            case '\n': out.append("\\n");  break;
            case '\r': out.append("\\r");  break;
            case '\t': out.append("\\t");  break;
            default:   out.push_back(c);   break;
        }
    }
    return out;
}

ProdCrashBundle VjProdTelemetryCrashGuard::capture_fault_and_build_bundle(
    const ProdDsiFaultEvent& fault_ev,
    const ProdPpcRegisterFrame& live_regs
) {
    ++captured_faults_;
    ProdCrashBundle bundle{};
    bundle.fault_vector = fault_ev.fault_vector;
    bundle.fault_region = classify_mem_region(fault_ev.dar);
    bundle.fault_pc     = fault_ev.fault_pc;
    bundle.dar          = fault_ev.dar;
    bundle.dsisr        = fault_ev.dsisr;

    ProdPpcRegisterFrame saved_regs = live_regs;
    saved_regs.srr0 = fault_ev.fault_pc;
    bundle.os_context_saved = save_os_context_be(saved_regs, bundle.os_context_be);
    bundle.telemetry_summary = telemetry_summary();

    const ProdPiiScrubReport note_scrub = scrub_pii_text(fault_ev.raw_note);
    const ProdPiiScrubReport log_scrub  = scrub_pii_text(fault_ev.raw_extra_log);
    bundle.total_redactions = note_scrub.redaction_count + log_scrub.redaction_count;

    std::ostringstream txt{};
    txt << "=== Viewtiful Joe WinPort Crash Guard Report ===\n"
        << "Build: " << cfg_.build_sha << " | GameID: " << cfg_.game_id << " | Backend: " << cfg_.gpu_backend << "\n"
        << "FaultVector: " << fault_vector_name(fault_ev.fault_vector)
        << " | PC: " << hex_u32(fault_ev.fault_pc)
        << " | DAR: " << hex_u32(fault_ev.dar)
        << " | DSISR: " << hex_u32(fault_ev.dsisr)
        << " | WriteViolation: " << (fault_ev.is_write_violation ? "true" : "false") << "\n"
        << "OSContext776Saved: " << (bundle.os_context_saved ? "true" : "false")
        << " | TotalFrames: " << bundle.telemetry_summary.total_frames
        << " | WatchdogTrips: " << watchdog_trips_ << "\n"
        << "Note: " << note_scrub.scrubbed_text << "\n";
    if (!log_scrub.scrubbed_text.empty()) {
        txt << "ExtraLog: " << log_scrub.scrubbed_text << "\n";
    }
    bundle.sanitized_text_report = txt.str();

    std::ostringstream js{};
    js << "{\n"
       << "  \"build_sha\": \"" << json_escape(cfg_.build_sha) << "\",\n"
       << "  \"game_id\": \"" << json_escape(cfg_.game_id) << "\",\n"
       << "  \"fault_vector\": \"" << fault_vector_name(fault_ev.fault_vector) << "\",\n"
       << "  \"fault_pc\": \"" << hex_u32(fault_ev.fault_pc) << "\",\n"
       << "  \"dar\": \"" << hex_u32(fault_ev.dar) << "\",\n"
       << "  \"dsisr\": \"" << hex_u32(fault_ev.dsisr) << "\",\n"
       << "  \"os_context_bytes\": " << kProdOsContextBytes << ",\n"
       << "  \"total_redactions\": " << bundle.total_redactions << ",\n"
       << "  \"total_frames\": " << bundle.telemetry_summary.total_frames << ",\n"
       << "  \"watchdog_trips\": " << watchdog_trips_ << ",\n"
       << "  \"note\": \"" << json_escape(note_scrub.scrubbed_text) << "\",\n"
       << "  \"extra_log\": \"" << json_escape(log_scrub.scrubbed_text) << "\"\n"
       << "}\n";
    bundle.sanitized_json_bundle = js.str();

    bundle.pii_clean = note_scrub.pii_clean &&
                       log_scrub.pii_clean &&
                       !contains_unredacted_pii(bundle.sanitized_text_report) &&
                       !contains_unredacted_pii(bundle.sanitized_json_bundle);
    bundle.ok = bundle.os_context_saved && bundle.pii_clean;
    return bundle;
}

bool VjProdTelemetryCrashGuard::write_crash_bundle_files(
    const std::filesystem::path& output_dir,
    std::string_view stem,
    const ProdCrashBundle& bundle,
    std::filesystem::path& out_json_path,
    std::filesystem::path& out_text_path,
    std::string& out_err
) const {
    if (stem.empty()) {
        out_err = "Bundle stem cannot be empty";
        return false;
    }
    std::error_code ec{};
    std::filesystem::create_directories(output_dir, ec);
    if (ec) {
        out_err = "Failed to create crash output directory: " + ec.message();
        return false;
    }

    out_json_path = output_dir / (std::string(stem) + ".json");
    out_text_path = output_dir / (std::string(stem) + ".txt");

    {
        std::ofstream jfs(out_json_path, std::ios::binary | std::ios::trunc);
        if (!jfs.is_open()) {
            out_err = "Failed to open JSON bundle file for write";
            return false;
        }
        jfs.write(bundle.sanitized_json_bundle.data(), static_cast<std::streamsize>(bundle.sanitized_json_bundle.size()));
        jfs.flush();
        if (!jfs.good()) {
            out_err = "Failed to write JSON bundle file";
            return false;
        }
        jfs.close();
    }

    {
        std::ofstream tfs(out_text_path, std::ios::binary | std::ios::trunc);
        if (!tfs.is_open()) {
            out_err = "Failed to open text report file for write";
            return false;
        }
        tfs.write(bundle.sanitized_text_report.data(), static_cast<std::streamsize>(bundle.sanitized_text_report.size()));
        tfs.flush();
        if (!tfs.good()) {
            out_err = "Failed to write text report file";
            return false;
        }
        tfs.close();
    }

    return true;
}

} // namespace vj::runtime
