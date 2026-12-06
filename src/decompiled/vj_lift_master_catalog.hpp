#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Master Lifted SDK + Game Anchor Catalog & Audit Suite
// Consolidates ALL verified GVFJ08 Rev 0 code entry points and MEM1 data
// anchors from:
//   - include/vj_game_adapter.hpp (SdkAnchorMap & Gvfj08DataAnchors)
//   - re_data/re_anchors_phase4_gameplay.json
//   - re_data/vj_sdk_matches.json & re_data/vj_text_symbols.json
// Provides automated DecompDispatchRegistry Zero Non-Entry Rule self-audits.
// Standalone C++20 (/W4 clean), zero <windows.h>, zero fabricated addresses.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string_view>
#include <vector>

#include "decompiled/vj_decomp_dispatch_registry.hpp"
#include "runtime/vj_ppc_runtime.hpp"

namespace vj::decompiled {

enum class LiftAnchorDomain : uint8_t {
    SdkOs          = 0u,
    SdkDvd         = 1u,
    SdkVi          = 2u,
    SdkGx          = 3u,
    SdkAudio       = 4u,
    SdkPad         = 5u,
    SdkMtx         = 6u,
    GameMainLoop   = 7u,
    GameTitleFsm   = 8u,
    GameCameraFont = 9u,
    GameVfx        = 10u,
    GameDataGlobal = 11u
};

enum class LiftAnchorKind : uint8_t {
    CodeEntry   = 0u,
    DataGlobal  = 1u,
    RodataConst = 2u
};

struct LiftAnchorDescriptor {
    uint32_t         address         = 0u;
    std::string_view name{};
    std::string_view source_evidence{};
    LiftAnchorDomain domain          = LiftAnchorDomain::SdkOs;
    LiftAnchorKind   kind            = LiftAnchorKind::CodeEntry;
};

struct LiftCatalogAuditSummary {
    size_t total_descriptors          = 0u;
    size_t code_entry_count           = 0u;
    size_t data_anchor_count          = 0u;
    size_t verified_in_registry_count = 0u;
    size_t missing_from_registry_count = 0u;
    size_t unaligned_code_count       = 0u;
    size_t out_of_text_code_count     = 0u;
    size_t duplicate_address_count    = 0u;
    bool   passed                     = false;
};

[[nodiscard]] std::string_view lift_anchor_domain_to_string(LiftAnchorDomain domain) noexcept;
[[nodiscard]] std::string_view lift_anchor_kind_to_string(LiftAnchorKind kind) noexcept;

class VjLiftMasterCatalog {
public:
    // Verified GVFJ08 Rev 0 main.dol .text & SDA bounds
    static constexpr uint32_t kTextSectionStart = 0x80003100u;
    static constexpr uint32_t kTextSectionEnd   = 0x801F6760u;
    static constexpr uint32_t kR13Sda1Base      = 0x80340440u;
    static constexpr uint32_t kR2Sda2Base       = 0x80350440u;

    // Returns the complete static catalog of verified GVFJ08 anchors.
    [[nodiscard]] static std::span<const LiftAnchorDescriptor> all_descriptors() noexcept;

    [[nodiscard]] static const LiftAnchorDescriptor* find_by_address(uint32_t ppc_va) noexcept;
    [[nodiscard]] static const LiftAnchorDescriptor* find_by_name(std::string_view name) noexcept;
    [[nodiscard]] static std::vector<LiftAnchorDescriptor> filter_by_domain(LiftAnchorDomain domain);

    // Registers all CodeEntry anchors from the catalog into DecompDispatchRegistry.
    [[nodiscard]] static size_t register_all_code_entries(DecompDispatchRegistry& registry);

    // Audits every CodeEntry in the catalog against an already-populated DecompDispatchRegistry.
    [[nodiscard]] static LiftCatalogAuditSummary audit_against_registry(
        const DecompDispatchRegistry& registry
    ) noexcept;

    // Loads a vj_text_symbols.json file into a fresh DecompDispatchRegistry and audits all CodeEntry anchors.
    [[nodiscard]] static bool audit_against_symbol_manifest_file(
        const std::filesystem::path& manifest_path,
        LiftCatalogAuditSummary& out_summary
    );

    // Verifies all catalog entries have zero duplicate addresses and valid MEM1 ranges.
    [[nodiscard]] static bool self_check_integrity() noexcept;
};

} // namespace vj::decompiled
