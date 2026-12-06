#include "vj_rel_module_loader.hpp"

#include <cstdint>
#include <iostream>
#include <vector>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "FAIL at line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check((expr), #expr, __LINE__)

void push_be16(std::vector<uint8_t>& buf, uint16_t v) {
    buf.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
    buf.push_back(static_cast<uint8_t>(v & 0xFFu));
}

void push_be32(std::vector<uint8_t>& buf, uint32_t v) {
    buf.push_back(static_cast<uint8_t>((v >> 24u) & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 16u) & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
    buf.push_back(static_cast<uint8_t>(v & 0xFFu));
}

void patch_be32(std::vector<uint8_t>& buf, size_t offset, uint32_t v) {
    buf[offset + 0u] = static_cast<uint8_t>((v >> 24u) & 0xFFu);
    buf[offset + 1u] = static_cast<uint8_t>((v >> 16u) & 0xFFu);
    buf[offset + 2u] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
    buf[offset + 3u] = static_cast<uint8_t>(v & 0xFFu);
}

struct SyntheticSection {
    bool                 executable = false;
    bool                 is_bss     = false;
    uint32_t             bss_len    = 0u;
    std::vector<uint8_t> data{};
};

struct SyntheticImport {
    uint32_t                              module_id = 0u;
    std::vector<vj::runtime::RelRelocEntry> relocs{};
};

std::vector<uint8_t> build_synthetic_rel(
    uint32_t module_id,
    uint32_t version,
    uint32_t bss_size,
    uint8_t prolog_sec,
    uint32_t prolog_off,
    uint8_t epilog_sec,
    uint32_t epilog_off,
    uint8_t unresolved_sec,
    uint32_t unresolved_off,
    const std::vector<SyntheticSection>& sections,
    const std::vector<SyntheticImport>& imports
) {
    std::vector<uint8_t> out;
    const size_t hdr_size = (version >= 3u) ? 0x4Cu : ((version == 2u) ? 0x48u : 0x40u);
    out.resize(hdr_size, 0u);

    const uint32_t sec_table_off = static_cast<uint32_t>(out.size());
    out.resize(out.size() + sections.size() * 8u, 0u);

    std::vector<uint32_t> sec_file_offsets(sections.size(), 0u);
    for (size_t i = 0u; i < sections.size(); ++i) {
        if (!sections[i].is_bss && !sections[i].data.empty()) {
            while ((out.size() & 3u) != 0u) {
                out.push_back(0u);
            }
            sec_file_offsets[i] = static_cast<uint32_t>(out.size());
            out.insert(out.end(), sections[i].data.begin(), sections[i].data.end());
        }
    }

    while ((out.size() & 3u) != 0u) {
        out.push_back(0u);
    }
    const uint32_t imp_table_off = static_cast<uint32_t>(out.size());
    const uint32_t imp_table_len = static_cast<uint32_t>(imports.size() * 8u);
    out.resize(out.size() + imp_table_len, 0u);

    const uint32_t rel_table_off = static_cast<uint32_t>(out.size());
    for (size_t i = 0u; i < imports.size(); ++i) {
        const uint32_t stream_off = static_cast<uint32_t>(out.size());
        patch_be32(out, imp_table_off + i * 8u, imports[i].module_id);
        patch_be32(out, imp_table_off + i * 8u + 4u, stream_off);

        for (const auto& r : imports[i].relocs) {
            push_be16(out, r.offset_delta);
            out.push_back(static_cast<uint8_t>(r.type));
            out.push_back(r.section);
            push_be32(out, r.addend);
        }
    }

    // Write section info table
    for (size_t i = 0u; i < sections.size(); ++i) {
        uint32_t raw_off = sec_file_offsets[i];
        if (sections[i].executable && raw_off != 0u) {
            raw_off |= 1u;
        }
        const uint32_t len = sections[i].is_bss ? sections[i].bss_len : static_cast<uint32_t>(sections[i].data.size());
        patch_be32(out, sec_table_off + i * 8u, raw_off);
        patch_be32(out, sec_table_off + i * 8u + 4u, len);
    }

    // Populate OSModule header
    patch_be32(out, 0x00u, module_id);
    patch_be32(out, 0x0Cu, static_cast<uint32_t>(sections.size()));
    patch_be32(out, 0x10u, sec_table_off);
    patch_be32(out, 0x1Cu, version);
    patch_be32(out, 0x20u, bss_size);
    patch_be32(out, 0x24u, rel_table_off);
    patch_be32(out, 0x28u, imp_table_off);
    patch_be32(out, 0x2Cu, imp_table_len);
    out[0x30u] = prolog_sec;
    out[0x31u] = epilog_sec;
    out[0x32u] = unresolved_sec;
    out[0x33u] = 0u;
    patch_be32(out, 0x34u, prolog_off);
    patch_be32(out, 0x38u, epilog_off);
    patch_be32(out, 0x3Cu, unresolved_off);
    if (version >= 2u) {
        patch_be32(out, 0x40u, 32u);
        patch_be32(out, 0x44u, 32u);
    }
    if (version >= 3u) {
        patch_be32(out, 0x48u, imp_table_off);
    }
    return out;
}

void test_full_rel_roundtrip_and_all_relocations() {
    using namespace vj::runtime;

    // Build synthetic v3 REL module:
    // Sec 0: null section
    // Sec 1 (.text, executable): 8 instructions (32 bytes)
    // Sec 2 (.data): 16 bytes
    // Sec 3 (.bss): 64 bytes
    std::vector<uint8_t> text_sec;
    push_be32(text_sec, 0x48000001u); // +0x00: bl (R_PPC_REL24 to self sec1 + 0x18)
    push_be32(text_sec, 0x41820000u); // +0x04: beq (R_PPC_REL14 to self sec1 + 0x14)
    push_be32(text_sec, 0x3C600000u); // +0x08: lis r3, 0 (R_PPC_ADDR16_HA at +0x0A)
    push_be32(text_sec, 0x38630000u); // +0x0C: addi r3, r3, 0 (R_PPC_ADDR16_LO at +0x0E)
    push_be32(text_sec, 0x3C800000u); // +0x10: lis r4, 0 (R_PPC_ADDR16_HI at +0x12)
    push_be32(text_sec, 0x48000002u); // +0x14: ba (R_PPC_ADDR24 to DOL symbol)
    push_be32(text_sec, 0x4E800020u); // +0x18: blr (prolog)
    push_be32(text_sec, 0x4E800020u); // +0x1C: blr (epilog)

    std::vector<uint8_t> data_sec(16u, 0u);
    std::vector<SyntheticSection> sections = {
        { false, false, 0u, {} },
        { true,  false, 0u, text_sec },
        { false, false, 0u, data_sec },
        { false, true,  64u, {} }
    };

    // Target DOL symbol with bit 15 set (0x10028004) to exercise R_PPC_ADDR16_HA (+1 carry)
    constexpr uint32_t kDolTargetAddr = 0x10028004u;
    constexpr uint32_t kExtSecBase    = 0x20040000u;

    std::vector<SyntheticImport> imports = {
        // Import 0: self module (id = 7)
        {
            7u,
            {
                { 0u,  RelocType::DolphinSection, 1u, 0u },
                { 0u,  RelocType::PpcRel24,       1u, 0x18u }, // +0x00 -> +0x18 (delta = +0x18)
                { 4u,  RelocType::PpcRel14,       1u, 0x14u }, // +0x04 -> +0x14 (delta = +0x10)
                { 0u,  RelocType::PpcNone,        0u, 0u },
                { 0u,  RelocType::DolphinSection, 2u, 0u },
                { 0u,  RelocType::PpcAddr32,      3u, 0x10u }, // data[0..3] = &bss + 0x10
                { 4u,  RelocType::DolphinNop,     0u, 0u },    // advance +4
                { 4u,  RelocType::PpcAddr16,      2u, 0x04u }, // data[8..9] = low16(&data + 4)
                { 0u,  RelocType::DolphinEnd,     0u, 0u }
            }
        },
        // Import 1: main DOL (id = 0)
        {
            0u,
            {
                { 0u,  RelocType::DolphinSection, 1u, 0u },
                { 10u, RelocType::PpcAddr16Ha,    0u, kDolTargetAddr }, // +0x0A -> 0x1003
                { 4u,  RelocType::PpcAddr16Lo,    0u, kDolTargetAddr }, // +0x0E -> 0x8004
                { 4u,  RelocType::PpcAddr16Hi,    0u, kDolTargetAddr }, // +0x12 -> 0x1002
                { 2u,  RelocType::PpcAddr24,      0u, 0x00123458u },    // +0x14 -> ba 0x00123458
                { 0u,  RelocType::DolphinEnd,     0u, 0u }
            }
        },
        // Import 2: external REL module (id = 9)
        {
            9u,
            {
                { 0u,  RelocType::DolphinSection, 2u, 0u },
                { 12u, RelocType::PpcAddr32,      1u, 0x40u }, // data[12..15] = kExtSecBase + 0x40
                { 0u,  RelocType::DolphinEnd,     0u, 0u }
            }
        }
    };

    const auto rel_bytes = build_synthetic_rel(
        7u, 3u, 64u, 1u, 0x18u, 1u, 0x1Cu, 1u, 0x1Cu, sections, imports
    );

    const auto parsed = RelModuleLoader::parse_rel(rel_bytes);
    VJ_CHECK(parsed.ok);
    VJ_CHECK(parsed.module.header.id == 7u);
    VJ_CHECK(parsed.module.header.version == 3u);
    VJ_CHECK(parsed.module.sections.size() == 4u);
    VJ_CHECK(parsed.module.sections[1].executable);
    VJ_CHECK(parsed.module.sections[3].is_bss);
    VJ_CHECK(parsed.module.imports.size() == 3u);

    RelMemoryRegion mem(0x10000000u, 0x00010000u);
    const auto loaded = RelModuleLoader::load_into_memory(parsed.module, mem, 0x10000100u);
    VJ_CHECK(loaded.ok);
    VJ_CHECK(loaded.base_vaddr == 0x10000100u);
    VJ_CHECK(loaded.prolog_vaddr == loaded.loaded_sections[1].loaded_vaddr + 0x18u);
    VJ_CHECK(loaded.epilog_vaddr == loaded.loaded_sections[1].loaded_vaddr + 0x1Cu);

    const auto stats = RelModuleLoader::apply_relocations(
        parsed.module,
        loaded.loaded_sections,
        mem,
        [&](uint32_t mod_id, uint8_t sec_idx, uint32_t& out_base) -> bool {
            if (mod_id == 9u && sec_idx == 1u) {
                out_base = kExtSecBase;
                return true;
            }
            return false;
        }
    );
    VJ_CHECK(stats.ok);
    VJ_CHECK(stats.applied_count == 9u);
    VJ_CHECK(stats.nop_count == 1u);
    VJ_CHECK(stats.section_switch_count == 4u);
    VJ_CHECK(stats.skipped_unresolved_imports == 0u);

    // Verify patched instructions in section 1
    const uint32_t sec1 = loaded.loaded_sections[1].loaded_vaddr;
    const uint32_t sec2 = loaded.loaded_sections[2].loaded_vaddr;
    const uint32_t sec3 = loaded.loaded_sections[3].loaded_vaddr;

    uint32_t w = 0u;
    uint16_t h = 0u;
    VJ_CHECK(mem.read_be32(sec1 + 0x00u, w) && w == 0x48000019u); // bl +0x18
    VJ_CHECK(mem.read_be32(sec1 + 0x04u, w) && w == 0x41820010u); // beq +0x10
    VJ_CHECK(mem.read_be16(sec1 + 0x0Au, h) && h == 0x1003u);     // ADDR16_HA with +1 carry
    VJ_CHECK(mem.read_be16(sec1 + 0x0Eu, h) && h == 0x8004u);     // ADDR16_LO
    VJ_CHECK(mem.read_be16(sec1 + 0x12u, h) && h == 0x1002u);     // ADDR16_HI
    VJ_CHECK(mem.read_be32(sec1 + 0x14u, w) && w == 0x4812345Au); // ba 0x00123458

    // Verify patched pointers in section 2
    VJ_CHECK(mem.read_be32(sec2 + 0x00u, w) && w == sec3 + 0x10u);
    VJ_CHECK(mem.read_be16(sec2 + 0x08u, h) && h == static_cast<uint16_t>((sec2 + 4u) & 0xFFFFu));
    VJ_CHECK(mem.read_be32(sec2 + 0x0Cu, w) && w == kExtSecBase + 0x40u);
}

void test_error_handling_and_range_validation() {
    using namespace vj::runtime;

    // Truncated header must fail cleanly
    std::vector<uint8_t> tiny(16u, 0u);
    VJ_CHECK(!RelModuleLoader::parse_rel(tiny).ok);

    // Out-of-range R_PPC_REL14 branch must fail cleanly
    std::vector<uint8_t> text_sec;
    push_be32(text_sec, 0x41820000u);
    std::vector<SyntheticSection> sections = {
        { false, false, 0u, {} },
        { true,  false, 0u, text_sec }
    };
    std::vector<SyntheticImport> bad_imports = {
        {
            0u,
            {
                { 0u, RelocType::DolphinSection, 1u, 0u },
                { 0u, RelocType::PpcRel14,       0u, 0x10050000u }, // > +32KB away from 0x10000100
                { 0u, RelocType::DolphinEnd,     0u, 0u }
            }
        }
    };
    const auto bad_rel = build_synthetic_rel(3u, 2u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, sections, bad_imports);
    const auto parsed = RelModuleLoader::parse_rel(bad_rel);
    VJ_CHECK(parsed.ok);

    RelMemoryRegion mem(0x10000000u, 0x4000u);
    const auto loaded = RelModuleLoader::load_into_memory(parsed.module, mem, 0x10000100u);
    VJ_CHECK(loaded.ok);
    const auto stats = RelModuleLoader::apply_relocations(parsed.module, loaded.loaded_sections, mem);
    VJ_CHECK(!stats.ok);
}

} // namespace

int main() {
    test_full_rel_roundtrip_and_all_relocations();
    test_error_handling_and_range_validation();

    std::cout << "test_rel_module_loader: passed=" << g_passed
              << " failed=" << g_failed << "\n";
    return (g_failed == 0) ? 0 : 1;
}
