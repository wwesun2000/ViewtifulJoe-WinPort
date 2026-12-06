#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

namespace vj::runtime {

// Clean-room GameCube OSModule (.rel) relocation types
enum class RelocType : uint8_t {
    PpcNone           = 0u,
    PpcAddr32         = 1u,
    PpcAddr24         = 2u,
    PpcAddr16         = 3u,
    PpcAddr16Lo       = 4u,
    PpcAddr16Hi       = 5u,
    PpcAddr16Ha       = 6u,
    PpcAddr14         = 7u,
    PpcAddr14BrTaken  = 8u,
    PpcAddr14BrNTaken = 9u,
    PpcRel24          = 10u,
    PpcRel14          = 11u,
    PpcRel14BrTaken   = 12u,
    PpcRel14BrNTaken  = 13u,
    DolphinNop        = 201u,
    DolphinSection    = 202u,
    DolphinEnd        = 203u
};

struct RelHeader {
    uint32_t id                  = 0u;
    uint32_t next_link           = 0u;
    uint32_t prev_link           = 0u;
    uint32_t num_sections        = 0u;
    uint32_t section_info_offset = 0u;
    uint32_t name_offset         = 0u;
    uint32_t name_size           = 0u;
    uint32_t version             = 0u; // 1, 2, or 3
    uint32_t bss_size            = 0u;
    uint32_t rel_offset          = 0u;
    uint32_t imp_offset          = 0u;
    uint32_t imp_size            = 0u;
    uint8_t  prolog_section      = 0u;
    uint8_t  epilog_section      = 0u;
    uint8_t  unresolved_section  = 0u;
    uint8_t  bss_section         = 0u;
    uint32_t prolog_offset       = 0u;
    uint32_t epilog_offset       = 0u;
    uint32_t unresolved_offset   = 0u;
    uint32_t align               = 32u; // version >= 2
    uint32_t bss_align           = 32u; // version >= 2
    uint32_t fix_size            = 0u;  // version >= 3
};

struct RelSectionInfo {
    uint32_t index        = 0u;
    uint32_t file_offset  = 0u;
    uint32_t length       = 0u;
    bool     executable   = false;
    bool     is_bss       = false;
    uint32_t loaded_vaddr = 0u;
};

struct RelRelocEntry {
    uint16_t  offset_delta = 0u;
    RelocType type         = RelocType::PpcNone;
    uint8_t   section      = 0u;
    uint32_t  addend       = 0u;
};

struct RelImportEntry {
    uint32_t                   module_id    = 0u; // 0 = main DOL, == header.id = self
    uint32_t                   reloc_offset = 0u;
    std::vector<RelRelocEntry> relocations{};
};

struct ParsedRelModule {
    RelHeader                   header{};
    std::vector<RelSectionInfo> sections{};
    std::vector<RelImportEntry> imports{};
    std::vector<uint8_t>        raw_image{};
};

struct RelParseResult {
    bool            ok = false;
    std::string     error{};
    ParsedRelModule module{};
};

// Standalone big-endian virtual address memory window for clean-room .rel loading and patching
class RelMemoryRegion {
public:
    RelMemoryRegion(uint32_t base_vaddr, size_t size_bytes);

    [[nodiscard]] uint32_t base_vaddr() const noexcept { return base_vaddr_; }
    [[nodiscard]] size_t size_bytes() const noexcept { return bytes_.size(); }
    [[nodiscard]] bool contains(uint32_t vaddr, size_t len) const noexcept;

    [[nodiscard]] bool read_be16(uint32_t vaddr, uint16_t& out_val) const noexcept;
    [[nodiscard]] bool read_be32(uint32_t vaddr, uint32_t& out_val) const noexcept;
    [[nodiscard]] bool write_be16(uint32_t vaddr, uint16_t val) noexcept;
    [[nodiscard]] bool write_be32(uint32_t vaddr, uint32_t val) noexcept;
    [[nodiscard]] bool write_bytes(uint32_t vaddr, std::span<const uint8_t> src) noexcept;
    [[nodiscard]] bool zero_range(uint32_t vaddr, size_t len) noexcept;

    [[nodiscard]] const std::vector<uint8_t>& raw_bytes() const noexcept { return bytes_; }

private:
    uint32_t             base_vaddr_ = 0u;
    std::vector<uint8_t> bytes_{};
};

struct RelLoadResult {
    bool                        ok                    = false;
    std::string                 error{};
    uint32_t                    module_id             = 0u;
    uint32_t                    base_vaddr            = 0u;
    uint32_t                    bss_vaddr             = 0u;
    uint32_t                    total_allocated_bytes = 0u;
    uint32_t                    prolog_vaddr          = 0u;
    uint32_t                    epilog_vaddr          = 0u;
    uint32_t                    unresolved_vaddr      = 0u;
    std::vector<RelSectionInfo> loaded_sections{};
};

struct RelRelocStats {
    bool        ok                         = false;
    std::string error{};
    uint32_t    applied_count              = 0u;
    uint32_t    nop_count                  = 0u;
    uint32_t    section_switch_count       = 0u;
    uint32_t    imports_processed          = 0u;
    uint32_t    skipped_unresolved_imports = 0u;
};

using RelExternalSectionResolver = std::function<bool(uint32_t module_id, uint8_t section_idx, uint32_t& out_section_vaddr)>;

class RelModuleLoader {
public:
    static RelParseResult parse_rel(std::span<const uint8_t> raw_bytes);

    static RelLoadResult load_into_memory(
        const ParsedRelModule& mod,
        RelMemoryRegion& mem,
        uint32_t load_vaddr
    );

    static RelRelocStats apply_relocations(
        const ParsedRelModule& mod,
        const std::vector<RelSectionInfo>& loaded_sections,
        RelMemoryRegion& mem,
        const RelExternalSectionResolver& external_resolver = {}
    );
};

} // namespace vj::runtime
