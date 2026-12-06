#include "vj_savestate_verifier.hpp"

#include <algorithm>
#include <cstdio>

namespace vj::runtime {

uint64_t VjSavestateVerifier::fnv1a_64(const void* data, size_t len, uint64_t seed) noexcept {
    uint64_t h = seed;
    const auto* bytes = static_cast<const uint8_t*>(data);
    for (size_t i = 0u; i < len; ++i) {
        h ^= static_cast<uint64_t>(bytes[i]);
        h *= 1099511628211ull;
    }
    return h;
}

uint32_t VjSavestateVerifier::crc32_ieee(const void* data, size_t len, uint32_t seed) noexcept {
    uint32_t crc = ~seed;
    const auto* bytes = static_cast<const uint8_t*>(data);
    for (size_t i = 0u; i < len; ++i) {
        crc ^= static_cast<uint32_t>(bytes[i]);
        for (int b = 0; b < 8; ++b) {
            const uint32_t mask = static_cast<uint32_t>(-(static_cast<int32_t>(crc & 1u)));
            crc = (crc >> 1u) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

SavestateCheckpoint VjSavestateVerifier::capture_checkpoint(
    uint64_t frame_idx,
    const PPCContext& ctx,
    const Memory& mem,
    uint32_t page_size_bytes
) {
    SavestateCheckpoint cp{};
    cp.frame_index     = frame_idx;
    cp.page_size_bytes = (page_size_bytes >= 4096u) ? page_size_bytes : kDefaultPageSizeBytes;

    // 1. MEM1 hashing & page-level hashes
    const uint8_t* ram_ptr = mem.raw_ram();
    if (ram_ptr != nullptr) {
        cp.mem1_fnv1a = fnv1a_64(ram_ptr, kGcRamSize);
        cp.mem1_crc32 = crc32_ieee(ram_ptr, kGcRamSize);
        const size_t num_pages = (kGcRamSize + cp.page_size_bytes - 1u) / cp.page_size_bytes;
        cp.mem1_page_hashes.reserve(num_pages);
        for (size_t off = 0u; off < kGcRamSize; off += cp.page_size_bytes) {
            const size_t chunk = std::min<size_t>(cp.page_size_bytes, kGcRamSize - off);
            cp.mem1_page_hashes.push_back(fnv1a_64(ram_ptr + off, chunk));
        }
    }

    // 2. ARAM hashing & page-level hashes
    const uint8_t* aram_ptr = mem.raw_aram();
    const size_t aram_len   = mem.aram_size();
    if (aram_ptr != nullptr && aram_len > 0u) {
        cp.aram_fnv1a = fnv1a_64(aram_ptr, aram_len);
        cp.aram_crc32 = crc32_ieee(aram_ptr, aram_len);
        const size_t num_pages = (aram_len + cp.page_size_bytes - 1u) / cp.page_size_bytes;
        cp.aram_page_hashes.reserve(num_pages);
        for (size_t off = 0u; off < aram_len; off += cp.page_size_bytes) {
            const size_t chunk = std::min<size_t>(cp.page_size_bytes, aram_len - off);
            cp.aram_page_hashes.push_back(fnv1a_64(aram_ptr + off, chunk));
        }
    }

    // 3. PPC register hashes (GPR, FPR, PS0/PS1, GQR, SPR/CR/FPSCR)
    for (size_t i = 0u; i < 32u; ++i) {
        cp.gpr[i] = ctx.r[i];
    }
    cp.pc         = ctx.pc;
    cp.lr         = ctx.lr;
    cp.ctr        = ctx.ctr;
    cp.xer        = ctx.xer;
    cp.msr        = ctx.msr;
    cp.cr_packed  = ctx.pack_cr();
    cp.fpscr      = ctx.fpscr;
    cp.insn_count = ctx.insn_count;

    cp.gpr_fnv1a = fnv1a_64(ctx.r, sizeof(ctx.r));
    cp.fpr_fnv1a = fnv1a_64(ctx.f, sizeof(ctx.f));
    cp.ps_fnv1a  = fnv1a_64(ctx.ps1, sizeof(ctx.ps1), fnv1a_64(ctx.ps0, sizeof(ctx.ps0)));
    cp.gqr_fnv1a = fnv1a_64(ctx.gqr, sizeof(ctx.gqr));

    const uint64_t spr_words[9] = {
        static_cast<uint64_t>(cp.pc),
        static_cast<uint64_t>(cp.lr),
        static_cast<uint64_t>(cp.ctr),
        static_cast<uint64_t>(cp.xer),
        static_cast<uint64_t>(cp.msr),
        static_cast<uint64_t>(cp.cr_packed),
        static_cast<uint64_t>(cp.fpscr),
        ctx.tb_ticks,
        ctx.insn_count
    };
    cp.spr_fnv1a = fnv1a_64(spr_words, sizeof(spr_words));

    uint32_t ppc_crc = crc32_ieee(ctx.r, sizeof(ctx.r));
    ppc_crc = crc32_ieee(ctx.f, sizeof(ctx.f), ppc_crc);
    ppc_crc = crc32_ieee(ctx.ps0, sizeof(ctx.ps0), ppc_crc);
    ppc_crc = crc32_ieee(ctx.ps1, sizeof(ctx.ps1), ppc_crc);
    ppc_crc = crc32_ieee(ctx.gqr, sizeof(ctx.gqr), ppc_crc);
    ppc_crc = crc32_ieee(spr_words, sizeof(spr_words), ppc_crc);
    cp.ppc_crc32 = ppc_crc;

    // 4. GX FIFO counters hash
    const uint64_t gx_words[2] = { mem.fifo_bytes_written(), mem.fifo_write_count() };
    cp.gx_fnv1a = fnv1a_64(gx_words, sizeof(gx_words));

    // 5. Combined digest
    const uint64_t summary_words[9] = {
        cp.frame_index,
        cp.mem1_fnv1a,
        cp.aram_fnv1a,
        cp.gpr_fnv1a,
        cp.fpr_fnv1a,
        cp.ps_fnv1a,
        cp.gqr_fnv1a,
        cp.spr_fnv1a,
        cp.gx_fnv1a
    };
    cp.combined_fnv1a = fnv1a_64(summary_words, sizeof(summary_words));
    cp.combined_crc32 = crc32_ieee(summary_words, sizeof(summary_words));
    return cp;
}

SavestateDesyncReport VjSavestateVerifier::compare_checkpoints(
    const SavestateCheckpoint& a,
    const SavestateCheckpoint& b
) {
    SavestateDesyncReport rep{};
    rep.frame_a        = a.frame_index;
    rep.frame_b        = b.frame_index;
    rep.frame_mismatch = (a.frame_index != b.frame_index);
    rep.mem1_mismatch  = (a.mem1_fnv1a != b.mem1_fnv1a) || (a.mem1_crc32 != b.mem1_crc32);
    rep.aram_mismatch  = (a.aram_fnv1a != b.aram_fnv1a) || (a.aram_crc32 != b.aram_crc32);
    rep.gpr_mismatch   = (a.gpr_fnv1a != b.gpr_fnv1a);
    rep.fpr_mismatch   = (a.fpr_fnv1a != b.fpr_fnv1a);
    rep.ps_mismatch    = (a.ps_fnv1a != b.ps_fnv1a);
    rep.gqr_mismatch   = (a.gqr_fnv1a != b.gqr_fnv1a);
    rep.spr_mismatch   = (a.spr_fnv1a != b.spr_fnv1a);
    rep.gx_mismatch    = (a.gx_fnv1a != b.gx_fnv1a);

    if (rep.frame_mismatch) rep.mismatched_subsystems.push_back("frame_index");
    if (rep.mem1_mismatch)  rep.mismatched_subsystems.push_back("MEM1");
    if (rep.aram_mismatch)  rep.mismatched_subsystems.push_back("ARAM");
    if (rep.gpr_mismatch)   rep.mismatched_subsystems.push_back("PPC_GPR");
    if (rep.fpr_mismatch)   rep.mismatched_subsystems.push_back("PPC_FPR");
    if (rep.ps_mismatch)    rep.mismatched_subsystems.push_back("PPC_PS");
    if (rep.gqr_mismatch)   rep.mismatched_subsystems.push_back("PPC_GQR");
    if (rep.spr_mismatch)   rep.mismatched_subsystems.push_back("PPC_SPR");
    if (rep.gx_mismatch)    rep.mismatched_subsystems.push_back("GX_FIFO");

    if (rep.gpr_mismatch) {
        for (uint32_t i = 0u; i < 32u; ++i) {
            if (a.gpr[i] != b.gpr[i]) {
                rep.gpr_mismatches.push_back({i, a.gpr[i], b.gpr[i]});
            }
        }
    }

    auto diff_pages = [&](const char* region_name,
                          const std::vector<uint64_t>& pa,
                          const std::vector<uint64_t>& pb,
                          uint32_t page_sz) {
        const size_t n = std::min(pa.size(), pb.size());
        for (size_t i = 0u; i < n; ++i) {
            if (pa[i] != pb[i]) {
                SavestateRegionRangeMismatch mm{};
                mm.region       = region_name;
                mm.start_offset = static_cast<uint32_t>(i * static_cast<size_t>(page_sz));
                mm.end_offset   = mm.start_offset + page_sz;
                mm.hash_a       = pa[i];
                mm.hash_b       = pb[i];
                rep.range_mismatches.push_back(std::move(mm));
                if (rep.range_mismatches.size() >= 64u) {
                    break;
                }
            }
        }
    };

    if (rep.mem1_mismatch && a.page_size_bytes == b.page_size_bytes) {
        diff_pages("MEM1", a.mem1_page_hashes, b.mem1_page_hashes, a.page_size_bytes);
    }
    if (rep.aram_mismatch && a.page_size_bytes == b.page_size_bytes) {
        diff_pages("ARAM", a.aram_page_hashes, b.aram_page_hashes, a.page_size_bytes);
    }

    rep.identical = rep.mismatched_subsystems.empty();
    return rep;
}

std::string VjSavestateVerifier::format_desync_report_json(const SavestateDesyncReport& report) {
    std::string out;
    out.reserve(512u);
    out += "{";
    out += "\"identical\":";
    out += report.identical ? "true" : "false";
    out += ",\"frame_a\":" + std::to_string(report.frame_a);
    out += ",\"frame_b\":" + std::to_string(report.frame_b);
    out += ",\"mismatched_subsystems\":[";
    for (size_t i = 0u; i < report.mismatched_subsystems.size(); ++i) {
        if (i > 0u) out += ",";
        out += "\"" + report.mismatched_subsystems[i] + "\"";
    }
    out += "],\"gpr_mismatches\":[";
    for (size_t i = 0u; i < report.gpr_mismatches.size(); ++i) {
        if (i > 0u) out += ",";
        const auto& g = report.gpr_mismatches[i];
        out += "{\"reg\":" + std::to_string(g.reg_index) +
               ",\"value_a\":\"" + hex_u32(g.value_a) +
               "\",\"value_b\":\"" + hex_u32(g.value_b) + "\"}";
    }
    out += "],\"range_mismatches\":[";
    for (size_t i = 0u; i < report.range_mismatches.size(); ++i) {
        if (i > 0u) out += ",";
        const auto& r = report.range_mismatches[i];
        out += "{\"region\":\"" + r.region +
               "\",\"start_offset\":\"" + hex_u32(r.start_offset) +
               "\",\"end_offset\":\"" + hex_u32(r.end_offset) +
               "\",\"hash_a\":\"" + hex_u64(r.hash_a) +
               "\",\"hash_b\":\"" + hex_u64(r.hash_b) + "\"}";
    }
    out += "]}";
    return out;
}

std::string VjSavestateVerifier::hex_u32(uint32_t v) {
    char buf[16]{};
    std::snprintf(buf, sizeof(buf), "0x%08X", v);
    return std::string(buf);
}

std::string VjSavestateVerifier::hex_u64(uint64_t v) {
    char buf[24]{};
    std::snprintf(buf, sizeof(buf), "0x%016llX", static_cast<unsigned long long>(v));
    return std::string(buf);
}

} // namespace vj::runtime
