#include "vj_rel_module_loader.hpp"

#include <algorithm>
#include <cstring>

namespace vj::runtime {

namespace {

constexpr size_t kRelHeaderV1Size = 0x40u;
constexpr size_t kRelHeaderV2Size = 0x48u;
constexpr size_t kRelHeaderV3Size = 0x4Cu;
constexpr size_t kRelEntryBytes   = 8u;

inline uint16_t read_u16_be(const uint8_t* p) noexcept {
    return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8u) |
                                 static_cast<uint16_t>(p[1]));
}

inline uint32_t read_u32_be(const uint8_t* p) noexcept {
    return (static_cast<uint32_t>(p[0]) << 24u) |
           (static_cast<uint32_t>(p[1]) << 16u) |
           (static_cast<uint32_t>(p[2]) << 8u)  |
           static_cast<uint32_t>(p[3]);
}

inline void write_u16_be(uint8_t* p, uint16_t v) noexcept {
    p[0] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
    p[1] = static_cast<uint8_t>(v & 0xFFu);
}

inline void write_u32_be(uint8_t* p, uint32_t v) noexcept {
    p[0] = static_cast<uint8_t>((v >> 24u) & 0xFFu);
    p[1] = static_cast<uint8_t>((v >> 16u) & 0xFFu);
    p[2] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
    p[3] = static_cast<uint8_t>(v & 0xFFu);
}

inline uint32_t align_up(uint32_t value, uint32_t alignment) noexcept {
    const uint32_t a = (alignment == 0u) ? 4u : alignment;
    const uint32_t rem = value % a;
    return (rem == 0u) ? value : (value + (a - rem));
}

inline bool is_known_reloc_type(uint8_t raw) noexcept {
    switch (static_cast<RelocType>(raw)) {
        case RelocType::PpcNone:
        case RelocType::PpcAddr32:
        case RelocType::PpcAddr24:
        case RelocType::PpcAddr16:
        case RelocType::PpcAddr16Lo:
        case RelocType::PpcAddr16Hi:
        case RelocType::PpcAddr16Ha:
        case RelocType::PpcAddr14:
        case RelocType::PpcAddr14BrTaken:
        case RelocType::PpcAddr14BrNTaken:
        case RelocType::PpcRel24:
        case RelocType::PpcRel14:
        case RelocType::PpcRel14BrTaken:
        case RelocType::PpcRel14BrNTaken:
        case RelocType::DolphinNop:
        case RelocType::DolphinSection:
        case RelocType::DolphinEnd:
            return true;
    }
    return false;
}

} // namespace

// ============================================================================
// RelMemoryRegion Implementation
// ============================================================================

RelMemoryRegion::RelMemoryRegion(uint32_t base_vaddr, size_t size_bytes)
    : base_vaddr_(base_vaddr), bytes_(size_bytes, 0u) {}

bool RelMemoryRegion::contains(uint32_t vaddr, size_t len) const noexcept {
    if (vaddr < base_vaddr_) {
        return false;
    }
    const size_t offset = static_cast<size_t>(vaddr - base_vaddr_);
    if (offset > bytes_.size()) {
        return false;
    }
    return len <= (bytes_.size() - offset);
}

bool RelMemoryRegion::read_be16(uint32_t vaddr, uint16_t& out_val) const noexcept {
    out_val = 0u;
    if (!contains(vaddr, 2u)) {
        return false;
    }
    out_val = read_u16_be(&bytes_[static_cast<size_t>(vaddr - base_vaddr_)]);
    return true;
}

bool RelMemoryRegion::read_be32(uint32_t vaddr, uint32_t& out_val) const noexcept {
    out_val = 0u;
    if (!contains(vaddr, 4u)) {
        return false;
    }
    out_val = read_u32_be(&bytes_[static_cast<size_t>(vaddr - base_vaddr_)]);
    return true;
}

bool RelMemoryRegion::write_be16(uint32_t vaddr, uint16_t val) noexcept {
    if (!contains(vaddr, 2u)) {
        return false;
    }
    write_u16_be(&bytes_[static_cast<size_t>(vaddr - base_vaddr_)], val);
    return true;
}

bool RelMemoryRegion::write_be32(uint32_t vaddr, uint32_t val) noexcept {
    if (!contains(vaddr, 4u)) {
        return false;
    }
    write_u32_be(&bytes_[static_cast<size_t>(vaddr - base_vaddr_)], val);
    return true;
}

bool RelMemoryRegion::write_bytes(uint32_t vaddr, std::span<const uint8_t> src) noexcept {
    if (!contains(vaddr, src.size())) {
        return false;
    }
    if (!src.empty()) {
        std::memcpy(&bytes_[static_cast<size_t>(vaddr - base_vaddr_)], src.data(), src.size());
    }
    return true;
}

bool RelMemoryRegion::zero_range(uint32_t vaddr, size_t len) noexcept {
    if (!contains(vaddr, len)) {
        return false;
    }
    if (len > 0u) {
        std::memset(&bytes_[static_cast<size_t>(vaddr - base_vaddr_)], 0, len);
    }
    return true;
}

// ============================================================================
// RelModuleLoader Implementation
// ============================================================================

RelParseResult RelModuleLoader::parse_rel(std::span<const uint8_t> raw_bytes) {
    RelParseResult res{};
    if (raw_bytes.size() < kRelHeaderV1Size) {
        res.error = "REL image too small for v1 OSModule header";
        return res;
    }

    const uint8_t* data = raw_bytes.data();
    RelHeader& hdr = res.module.header;
    hdr.id                  = read_u32_be(data + 0x00u);
    hdr.next_link           = read_u32_be(data + 0x04u);
    hdr.prev_link           = read_u32_be(data + 0x08u);
    hdr.num_sections        = read_u32_be(data + 0x0Cu);
    hdr.section_info_offset = read_u32_be(data + 0x10u);
    hdr.name_offset         = read_u32_be(data + 0x14u);
    hdr.name_size           = read_u32_be(data + 0x18u);
    hdr.version             = read_u32_be(data + 0x1Cu);
    hdr.bss_size            = read_u32_be(data + 0x20u);
    hdr.rel_offset          = read_u32_be(data + 0x24u);
    hdr.imp_offset          = read_u32_be(data + 0x28u);
    hdr.imp_size            = read_u32_be(data + 0x2Cu);
    hdr.prolog_section      = data[0x30u];
    hdr.epilog_section      = data[0x31u];
    hdr.unresolved_section  = data[0x32u];
    hdr.bss_section         = data[0x33u];
    hdr.prolog_offset       = read_u32_be(data + 0x34u);
    hdr.epilog_offset       = read_u32_be(data + 0x38u);
    hdr.unresolved_offset   = read_u32_be(data + 0x3Cu);

    if (hdr.version < 1u || hdr.version > 3u) {
        res.error = "Unsupported REL header version";
        return res;
    }
    if (hdr.version >= 2u) {
        if (raw_bytes.size() < kRelHeaderV2Size) {
            res.error = "REL image too small for v2 header fields";
            return res;
        }
        hdr.align     = read_u32_be(data + 0x40u);
        hdr.bss_align = read_u32_be(data + 0x44u);
    }
    if (hdr.version >= 3u) {
        if (raw_bytes.size() < kRelHeaderV3Size) {
            res.error = "REL image too small for v3 header fields";
            return res;
        }
        hdr.fix_size = read_u32_be(data + 0x48u);
    }

    // Parse section info table
    if (hdr.num_sections == 0u || hdr.num_sections > 1024u) {
        res.error = "Invalid REL section count";
        return res;
    }
    const size_t sec_table_bytes = static_cast<size_t>(hdr.num_sections) * kRelEntryBytes;
    if (hdr.section_info_offset > raw_bytes.size() || sec_table_bytes > (raw_bytes.size() - hdr.section_info_offset)) {
        res.error = "REL section info table exceeds image bounds";
        return res;
    }

    res.module.sections.reserve(hdr.num_sections);
    for (uint32_t i = 0u; i < hdr.num_sections; ++i) {
        const size_t off = static_cast<size_t>(hdr.section_info_offset) + static_cast<size_t>(i) * kRelEntryBytes;
        const uint32_t raw_off = read_u32_be(data + off);
        const uint32_t sec_len = read_u32_be(data + off + 4u);

        RelSectionInfo info{};
        info.index       = i;
        info.executable  = (raw_off & 1u) != 0u;
        info.file_offset = raw_off & ~1u;
        info.length      = sec_len;
        info.is_bss      = (info.file_offset == 0u && info.length > 0u);

        if (!info.is_bss && info.file_offset != 0u) {
            if (info.file_offset > raw_bytes.size() || info.length > (raw_bytes.size() - info.file_offset)) {
                res.error = "REL section payload exceeds image bounds";
                return res;
            }
        }
        res.module.sections.push_back(info);
    }

    // Parse import table and each import's relocation command stream
    if ((hdr.imp_size % kRelEntryBytes) != 0u) {
        res.error = "REL import table size is not a multiple of 8 bytes";
        return res;
    }
    if (hdr.imp_size > 0u) {
        if (hdr.imp_offset > raw_bytes.size() || hdr.imp_size > (raw_bytes.size() - hdr.imp_offset)) {
            res.error = "REL import table exceeds image bounds";
            return res;
        }
        const uint32_t imp_count = hdr.imp_size / static_cast<uint32_t>(kRelEntryBytes);
        res.module.imports.reserve(imp_count);

        for (uint32_t i = 0u; i < imp_count; ++i) {
            const size_t ioff = static_cast<size_t>(hdr.imp_offset) + static_cast<size_t>(i) * kRelEntryBytes;
            RelImportEntry imp{};
            imp.module_id    = read_u32_be(data + ioff);
            imp.reloc_offset = read_u32_be(data + ioff + 4u);

            if (imp.reloc_offset >= raw_bytes.size()) {
                res.error = "REL import relocation offset exceeds image bounds";
                return res;
            }

            bool found_end = false;
            size_t cursor = imp.reloc_offset;
            while (cursor + kRelEntryBytes <= raw_bytes.size()) {
                const uint16_t delta   = read_u16_be(data + cursor);
                const uint8_t  raw_typ = data[cursor + 2u];
                const uint8_t  sec     = data[cursor + 3u];
                const uint32_t addend  = read_u32_be(data + cursor + 4u);
                cursor += kRelEntryBytes;

                if (!is_known_reloc_type(raw_typ)) {
                    res.error = "Unknown relocation type in REL stream";
                    return res;
                }

                RelRelocEntry entry{};
                entry.offset_delta = delta;
                entry.type         = static_cast<RelocType>(raw_typ);
                entry.section      = sec;
                entry.addend       = addend;
                imp.relocations.push_back(entry);

                if (entry.type == RelocType::DolphinEnd) {
                    found_end = true;
                    break;
                }
            }

            if (!found_end) {
                res.error = "REL relocation stream missing R_DOLPHIN_END terminator";
                return res;
            }
            res.module.imports.push_back(std::move(imp));
        }
    }

    res.module.raw_image.assign(raw_bytes.begin(), raw_bytes.end());
    res.ok = true;
    return res;
}

RelLoadResult RelModuleLoader::load_into_memory(
    const ParsedRelModule& mod,
    RelMemoryRegion& mem,
    uint32_t load_vaddr
) {
    RelLoadResult res{};
    res.module_id       = mod.header.id;
    res.loaded_sections = mod.sections;

    const uint32_t mod_align = (mod.header.align >= 4u) ? mod.header.align : 32u;
    const uint32_t bss_align = (mod.header.bss_align >= 4u) ? mod.header.bss_align : 32u;

    uint32_t cursor = align_up(load_vaddr, mod_align);
    res.base_vaddr  = cursor;

    // Copy all non-BSS sections into guest memory
    for (auto& sec : res.loaded_sections) {
        if (sec.length == 0u || sec.is_bss) {
            continue;
        }
        cursor = align_up(cursor, 4u);
        if (!mem.contains(cursor, sec.length)) {
            res.error = "Insufficient memory region capacity for REL section";
            return res;
        }
        const std::span<const uint8_t> payload(mod.raw_image.data() + sec.file_offset, sec.length);
        if (!mem.write_bytes(cursor, payload)) {
            res.error = "Failed to copy REL section bytes into memory";
            return res;
        }
        sec.loaded_vaddr = cursor;
        cursor += sec.length;
    }

    // Allocate and zero BSS region (both explicit BSS sections and header.bss_size)
    cursor = align_up(cursor, bss_align);
    res.bss_vaddr = cursor;

    uint32_t bss_assigned_bytes = 0u;
    for (auto& sec : res.loaded_sections) {
        if (!sec.is_bss) {
            continue;
        }
        if (!mem.contains(cursor, sec.length)) {
            res.error = "Insufficient memory region capacity for REL BSS section";
            return res;
        }
        if (!mem.zero_range(cursor, sec.length)) {
            res.error = "Failed to zero REL BSS section";
            return res;
        }
        sec.loaded_vaddr = cursor;
        cursor += sec.length;
        bss_assigned_bytes += sec.length;
    }

    if (mod.header.bss_size > bss_assigned_bytes) {
        const uint32_t extra_bss = mod.header.bss_size - bss_assigned_bytes;
        if (!mem.contains(cursor, extra_bss) || !mem.zero_range(cursor, extra_bss)) {
            res.error = "Insufficient memory region capacity for header BSS size";
            return res;
        }
        cursor += extra_bss;
    }

    res.total_allocated_bytes = cursor - res.base_vaddr;

    auto resolve_entry_point = [&](uint8_t sec_idx, uint32_t offset) -> uint32_t {
        if (sec_idx == 0u || sec_idx >= res.loaded_sections.size()) {
            return 0u;
        }
        const auto& sec = res.loaded_sections[sec_idx];
        if (sec.loaded_vaddr == 0u || offset >= sec.length) {
            return 0u;
        }
        return sec.loaded_vaddr + offset;
    };

    res.prolog_vaddr     = resolve_entry_point(mod.header.prolog_section, mod.header.prolog_offset);
    res.epilog_vaddr     = resolve_entry_point(mod.header.epilog_section, mod.header.epilog_offset);
    res.unresolved_vaddr = resolve_entry_point(mod.header.unresolved_section, mod.header.unresolved_offset);

    res.ok = true;
    return res;
}

RelRelocStats RelModuleLoader::apply_relocations(
    const ParsedRelModule& mod,
    const std::vector<RelSectionInfo>& loaded_sections,
    RelMemoryRegion& mem,
    const RelExternalSectionResolver& external_resolver
) {
    RelRelocStats stats{};

    for (const auto& imp : mod.imports) {
        ++stats.imports_processed;
        bool     has_dest_section = false;
        uint32_t dest_sec_base    = 0u;
        uint32_t dest_sec_len     = 0u;
        uint32_t current_offset   = 0u;

        for (const auto& entry : imp.relocations) {
            if (entry.type == RelocType::DolphinEnd) {
                break;
            }
            if (entry.type == RelocType::DolphinSection) {
                if (entry.section >= loaded_sections.size() || loaded_sections[entry.section].loaded_vaddr == 0u) {
                    stats.error = "R_DOLPHIN_SECTION references invalid or unloaded destination section";
                    return stats;
                }
                dest_sec_base    = loaded_sections[entry.section].loaded_vaddr;
                dest_sec_len     = loaded_sections[entry.section].length;
                current_offset   = 0u;
                has_dest_section = true;
                ++stats.section_switch_count;
                continue;
            }
            if (entry.type == RelocType::DolphinNop) {
                current_offset += entry.offset_delta;
                ++stats.nop_count;
                continue;
            }

            if (!has_dest_section) {
                stats.error = "Relocation entry encountered before R_DOLPHIN_SECTION";
                return stats;
            }
            current_offset += entry.offset_delta;

            if (entry.type == RelocType::PpcNone) {
                continue;
            }

            // Resolve symbol address S
            uint32_t target_addr = 0u;
            if (imp.module_id == 0u) {
                // Main DOL import: addend holds direct target address
                target_addr = entry.addend;
            } else if (imp.module_id == mod.header.id) {
                // Self-module relocation
                if (entry.section >= loaded_sections.size() || loaded_sections[entry.section].loaded_vaddr == 0u) {
                    stats.error = "Self relocation references invalid target section";
                    return stats;
                }
                target_addr = loaded_sections[entry.section].loaded_vaddr + entry.addend;
            } else {
                // External REL module relocation
                uint32_t ext_sec_base = 0u;
                if (!external_resolver || !external_resolver(imp.module_id, entry.section, ext_sec_base)) {
                    ++stats.skipped_unresolved_imports;
                    continue;
                }
                target_addr = ext_sec_base + entry.addend;
            }

            const uint32_t patch_vaddr = dest_sec_base + current_offset;
            const bool is_16bit = (entry.type == RelocType::PpcAddr16 ||
                                   entry.type == RelocType::PpcAddr16Lo ||
                                   entry.type == RelocType::PpcAddr16Hi ||
                                   entry.type == RelocType::PpcAddr16Ha);
            const uint32_t patch_width = is_16bit ? 2u : 4u;

            if (current_offset > dest_sec_len || patch_width > (dest_sec_len - current_offset)) {
                stats.error = "Relocation patch offset exceeds destination section bounds";
                return stats;
            }

            switch (entry.type) {
                case RelocType::PpcAddr32: {
                    if (!mem.write_be32(patch_vaddr, target_addr)) {
                        stats.error = "R_PPC_ADDR32 memory write failed";
                        return stats;
                    }
                    break;
                }
                case RelocType::PpcAddr24: {
                    if ((target_addr & 0x3u) != 0u) {
                        stats.error = "R_PPC_ADDR24 target not 4-byte aligned";
                        return stats;
                    }
                    uint32_t insn = 0u;
                    if (!mem.read_be32(patch_vaddr, insn)) {
                        stats.error = "R_PPC_ADDR24 memory read failed";
                        return stats;
                    }
                    insn = (insn & ~0x03FFFFFCu) | (target_addr & 0x03FFFFFCu);
                    if (!mem.write_be32(patch_vaddr, insn)) {
                        stats.error = "R_PPC_ADDR24 memory write failed";
                        return stats;
                    }
                    break;
                }
                case RelocType::PpcAddr16:
                case RelocType::PpcAddr16Lo: {
                    const uint16_t lo = static_cast<uint16_t>(target_addr & 0xFFFFu);
                    if (!mem.write_be16(patch_vaddr, lo)) {
                        stats.error = "R_PPC_ADDR16/LO memory write failed";
                        return stats;
                    }
                    break;
                }
                case RelocType::PpcAddr16Hi: {
                    const uint16_t hi = static_cast<uint16_t>((target_addr >> 16u) & 0xFFFFu);
                    if (!mem.write_be16(patch_vaddr, hi)) {
                        stats.error = "R_PPC_ADDR16_HI memory write failed";
                        return stats;
                    }
                    break;
                }
                case RelocType::PpcAddr16Ha: {
                    // Sign-adjusted high halfword for lis + signed 16-bit low offset
                    const uint16_t ha = static_cast<uint16_t>(((target_addr + 0x8000u) >> 16u) & 0xFFFFu);
                    if (!mem.write_be16(patch_vaddr, ha)) {
                        stats.error = "R_PPC_ADDR16_HA memory write failed";
                        return stats;
                    }
                    break;
                }
                case RelocType::PpcAddr14:
                case RelocType::PpcAddr14BrTaken:
                case RelocType::PpcAddr14BrNTaken: {
                    if ((target_addr & 0x3u) != 0u) {
                        stats.error = "R_PPC_ADDR14 target not 4-byte aligned";
                        return stats;
                    }
                    uint32_t insn = 0u;
                    if (!mem.read_be32(patch_vaddr, insn)) {
                        stats.error = "R_PPC_ADDR14 memory read failed";
                        return stats;
                    }
                    insn = (insn & ~0x0000FFFCu) | (target_addr & 0x0000FFFCu);
                    if (!mem.write_be32(patch_vaddr, insn)) {
                        stats.error = "R_PPC_ADDR14 memory write failed";
                        return stats;
                    }
                    break;
                }
                case RelocType::PpcRel24: {
                    const int64_t delta = static_cast<int64_t>(target_addr) - static_cast<int64_t>(patch_vaddr);
                    if ((delta & 3LL) != 0LL || delta < -0x02000000LL || delta > 0x01FFFFFCLL) {
                        stats.error = "R_PPC_REL24 displacement out of signed 26-bit branch range";
                        return stats;
                    }
                    uint32_t insn = 0u;
                    if (!mem.read_be32(patch_vaddr, insn)) {
                        stats.error = "R_PPC_REL24 memory read failed";
                        return stats;
                    }
                    insn = (insn & ~0x03FFFFFCu) | (static_cast<uint32_t>(delta) & 0x03FFFFFCu);
                    if (!mem.write_be32(patch_vaddr, insn)) {
                        stats.error = "R_PPC_REL24 memory write failed";
                        return stats;
                    }
                    break;
                }
                case RelocType::PpcRel14:
                case RelocType::PpcRel14BrTaken:
                case RelocType::PpcRel14BrNTaken: {
                    const int64_t delta = static_cast<int64_t>(target_addr) - static_cast<int64_t>(patch_vaddr);
                    if ((delta & 3LL) != 0LL || delta < -0x8000LL || delta > 0x7FFCLL) {
                        stats.error = "R_PPC_REL14 displacement out of signed 16-bit branch range";
                        return stats;
                    }
                    uint32_t insn = 0u;
                    if (!mem.read_be32(patch_vaddr, insn)) {
                        stats.error = "R_PPC_REL14 memory read failed";
                        return stats;
                    }
                    insn = (insn & ~0x0000FFFCu) | (static_cast<uint32_t>(delta) & 0x0000FFFCu);
                    if (!mem.write_be32(patch_vaddr, insn)) {
                        stats.error = "R_PPC_REL14 memory write failed";
                        return stats;
                    }
                    break;
                }
                case RelocType::PpcNone:
                case RelocType::DolphinNop:
                case RelocType::DolphinSection:
                case RelocType::DolphinEnd:
                    break;
            }
            ++stats.applied_count;
        }
    }

    stats.ok = true;
    return stats;
}

} // namespace vj::runtime
