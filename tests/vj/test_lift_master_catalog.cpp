#include "decompiled/vj_lift_master_catalog.hpp"

#include <cstdint>
#include <filesystem>
#include <iostream>

namespace {

int g_pass = 0;
int g_fail = 0;

void check_true(bool cond, const char* msg) {
    if (cond) {
        ++g_pass;
    } else {
        ++g_fail;
        std::cerr << "[FAIL] " << msg << "\n";
    }
}

int32_t dummy_lifted_handler(void* /*user_ctx*/, uint32_t arg0, uint32_t arg1) noexcept {
    return static_cast<int32_t>(arg0 ^ arg1);
}

} // namespace

int main() {
    using namespace vj::decompiled;

    // ---- 1. Catalog Integrity & Descriptor Count ----
    const auto all = VjLiftMasterCatalog::all_descriptors();
    check_true(all.size() == 72u, "master catalog contains all 72 verified GVFJ08 descriptors");
    check_true(VjLiftMasterCatalog::self_check_integrity(), "catalog integrity check (unique addrs/names, MEM1 bounds)");

    // ---- 2. Domain Filtering Coverage ----
    check_true(VjLiftMasterCatalog::filter_by_domain(LiftAnchorDomain::SdkOs).size() == 6u, "SdkOs count == 6");
    check_true(VjLiftMasterCatalog::filter_by_domain(LiftAnchorDomain::SdkDvd).size() == 4u, "SdkDvd count == 4");
    check_true(VjLiftMasterCatalog::filter_by_domain(LiftAnchorDomain::SdkVi).size() == 5u, "SdkVi count == 5");
    check_true(VjLiftMasterCatalog::filter_by_domain(LiftAnchorDomain::SdkGx).size() == 5u, "SdkGx count == 5");
    check_true(VjLiftMasterCatalog::filter_by_domain(LiftAnchorDomain::SdkAudio).size() == 3u, "SdkAudio count == 3");
    check_true(VjLiftMasterCatalog::filter_by_domain(LiftAnchorDomain::SdkPad).size() == 4u, "SdkPad count == 4");
    check_true(VjLiftMasterCatalog::filter_by_domain(LiftAnchorDomain::SdkMtx).size() == 3u, "SdkMtx count == 3");
    check_true(VjLiftMasterCatalog::filter_by_domain(LiftAnchorDomain::GameMainLoop).size() == 16u, "GameMainLoop count == 16");
    check_true(VjLiftMasterCatalog::filter_by_domain(LiftAnchorDomain::GameTitleFsm).size() == 8u, "GameTitleFsm count == 8");
    check_true(VjLiftMasterCatalog::filter_by_domain(LiftAnchorDomain::GameCameraFont).size() == 3u, "GameCameraFont count == 3");
    check_true(VjLiftMasterCatalog::filter_by_domain(LiftAnchorDomain::GameVfx).size() == 4u, "GameVfx count == 4");
    check_true(VjLiftMasterCatalog::filter_by_domain(LiftAnchorDomain::GameDataGlobal).size() == 11u, "GameDataGlobal count == 11");

    // ---- 3. Lookup by Address & Name Across Every Subsystem ----
    const auto* d_entry = VjLiftMasterCatalog::find_by_address(0x80003100u);
    check_true(d_entry != nullptr && d_entry->name == "dol_entry", "find dol_entry 0x80003100");
    const auto* d_os_init = VjLiftMasterCatalog::find_by_name("os_init");
    check_true(d_os_init != nullptr && d_os_init->address == 0x801BD6B8u, "find os_init 0x801BD6B8");
    const auto* d_vi_ret = VjLiftMasterCatalog::find_by_name("vi_get_retrace_count");
    check_true(d_vi_ret != nullptr && d_vi_ret->address == 0x801CEBF4u, "find vi_get_retrace_count 0x801CEBF4");
    const auto* d_gx_init = VjLiftMasterCatalog::find_by_name("gx_init");
    check_true(d_gx_init != nullptr && d_gx_init->address == 0x801E69DCu, "find gx_init 0x801E69DC");
    const auto* d_ax_init = VjLiftMasterCatalog::find_by_name("ax_init");
    check_true(d_ax_init != nullptr && d_ax_init->address == 0x801D3288u, "find ax_init 0x801D3288");
    const auto* d_pad_poll = VjLiftMasterCatalog::find_by_name("pad_poll_and_process");
    check_true(d_pad_poll != nullptr && d_pad_poll->address == 0x800F944Cu, "find pad_poll_and_process 0x800F944C");
    const auto* d_cam = VjLiftMasterCatalog::find_by_name("camera_persp_builder");
    check_true(d_cam != nullptr && d_cam->address == 0x80003E6Cu, "find camera_persp_builder 0x80003E6C");
    const auto* d_font = VjLiftMasterCatalog::find_by_name("font_2d_ortho_setup");
    check_true(d_font != nullptr && d_font->address == 0x8000BD8Cu, "find font_2d_ortho_setup 0x8000BD8C");
    const auto* d_vfx0 = VjLiftMasterCatalog::find_by_name("vfx_pass0_dispatcher");
    check_true(d_vfx0 != nullptr && d_vfx0->address == 0x801AA990u, "find vfx_pass0_dispatcher 0x801AA990");
    const auto* d_vfx_ov = VjLiftMasterCatalog::find_by_name("vfx_overlay_setup");
    check_true(d_vfx_ov != nullptr && d_vfx_ov->address == 0x801AACE8u, "find vfx_overlay_setup 0x801AACE8");
    const auto* d_gsys = VjLiftMasterCatalog::find_by_name("g_sys_ptr_va");
    check_true(d_gsys != nullptr && d_gsys->address == 0x80338F90u && d_gsys->kind == LiftAnchorKind::DataGlobal,
               "find g_sys_ptr_va 0x80338F90");
    const auto* d_aspect = VjLiftMasterCatalog::find_by_name("persp_aspect_main_va");
    check_true(d_aspect != nullptr && d_aspect->address == 0x801F6880u && d_aspect->kind == LiftAnchorKind::RodataConst,
               "find persp_aspect_main_va 0x801F6880");
    check_true(VjLiftMasterCatalog::find_by_address(0x80003104u) == nullptr, "unknown address returns nullptr");

    // ---- 4. Register All Code Entries & Audit Against DecompDispatchRegistry ----
    DecompDispatchRegistry reg(VjLiftMasterCatalog::kTextSectionStart, VjLiftMasterCatalog::kTextSectionEnd);
    const size_t registered_known = VjLiftMasterCatalog::register_all_code_entries(reg);
    check_true(registered_known == 61u, "registered all 61 CodeEntry anchors");

    const LiftCatalogAuditSummary self_audit = VjLiftMasterCatalog::audit_against_registry(reg);
    check_true(self_audit.passed, "self-audit against populated registry passes");
    check_true(self_audit.code_entry_count == 61u, "code_entry_count == 61");
    check_true(self_audit.data_anchor_count == 11u, "data_anchor_count == 11");
    check_true(self_audit.verified_in_registry_count == 61u, "all 61 code entries verified");
    check_true(self_audit.missing_from_registry_count == 0u, "0 missing entries");
    check_true(self_audit.unaligned_code_count == 0u, "0 unaligned code entries");
    check_true(self_audit.out_of_text_code_count == 0u, "0 out-of-text code entries");
    check_true(self_audit.duplicate_address_count == 0u, "0 duplicate addresses");

    // Zero Non-Entry Hook Rule negative tests
    check_true(reg.register_handler(0x80003104u, "illegal_mid_func", &dummy_lifted_handler) ==
               DispatchRegisterStatus::NonEntryHookRejected, "rejects mid-function non-entry address");
    check_true(reg.register_handler(0x80003102u, "unaligned_hook", &dummy_lifted_handler) ==
               DispatchRegisterStatus::UnalignedAddress, "rejects unaligned address");
    check_true(reg.register_handler(0x80338F90u, "data_addr_hook", &dummy_lifted_handler) ==
               DispatchRegisterStatus::OutOfTextSection, "rejects data address outside .text");
    check_true(reg.register_handler(0x80003E6Cu, "valid_cam_hook", &dummy_lifted_handler) ==
               DispatchRegisterStatus::Ok, "accepts verified entry 0x80003E6C");

    int32_t rc = 0;
    check_true(reg.dispatch(0x80003E6Cu, nullptr, 0x1234u, 0x00FFu, rc) && rc == static_cast<int32_t>(0x1234u ^ 0x00FFu),
               "dispatches registered hook cleanly");

    // ---- 5. Full Manifest Verification Against re_data/vj_text_symbols.json (if present in cwd) ----
    const std::filesystem::path manifest_path("re_data/vj_text_symbols.json");
    if (std::filesystem::exists(manifest_path)) {
        LiftCatalogAuditSummary manifest_audit{};
        const bool manifest_ok = VjLiftMasterCatalog::audit_against_symbol_manifest_file(manifest_path, manifest_audit);
        check_true(manifest_ok, "100% Zero Non-Entry Rule compliance against re_data/vj_text_symbols.json");
        check_true(manifest_audit.verified_in_registry_count == 61u && manifest_audit.missing_from_registry_count == 0u,
                   "all 61 catalog CodeEntry anchors exist verbatim in vj_text_symbols.json");
    } else {
        check_true(lift_anchor_domain_to_string(LiftAnchorDomain::GameVfx) == "GameVfx", "domain string helper");
        check_true(lift_anchor_kind_to_string(LiftAnchorKind::CodeEntry) == "CodeEntry", "kind string helper");
    }

    std::cout << "test_lift_master_catalog: PASS=" << g_pass << " FAIL=" << g_fail << "\n";
    return (g_fail == 0) ? 0 : 1;
}
