#include "decompiled/vj_lift_master_catalog.hpp"

#include <array>
#include <unordered_set>

namespace vj::decompiled {

namespace {

constexpr std::array<LiftAnchorDescriptor, 72> kMasterCatalog = {{
    // ---- Dolphin SDK: OS / Font (vj_game_adapter.hpp & vj_sdk_matches.json) ----
    { 0x80003100u, "dol_entry",              "vj_game_adapter.hpp", LiftAnchorDomain::SdkOs, LiftAnchorKind::CodeEntry },
    { 0x801BD6B8u, "os_init",                "vj_game_adapter.hpp", LiftAnchorDomain::SdkOs, LiftAnchorKind::CodeEntry },
    { 0x801BF944u, "os_report",              "vj_game_adapter.hpp", LiftAnchorDomain::SdkOs, LiftAnchorKind::CodeEntry },
    { 0x801BF9C4u, "os_panic",               "vj_game_adapter.hpp", LiftAnchorDomain::SdkOs, LiftAnchorKind::CodeEntry },
    { 0x801C03E4u, "os_load_font",           "vj_game_adapter.hpp", LiftAnchorDomain::SdkOs, LiftAnchorKind::CodeEntry },
    { 0x801C0718u, "os_get_font_texel",      "vj_game_adapter.hpp", LiftAnchorDomain::SdkOs, LiftAnchorKind::CodeEntry },

    // ---- Dolphin SDK: DVD ----
    { 0x801C91CCu, "dvd_fast_open",          "vj_game_adapter.hpp", LiftAnchorDomain::SdkDvd, LiftAnchorKind::CodeEntry },
    { 0x801C9240u, "dvd_open",               "vj_game_adapter.hpp", LiftAnchorDomain::SdkDvd, LiftAnchorKind::CodeEntry },
    { 0x801C9550u, "dvd_read_async_prio",    "vj_game_adapter.hpp", LiftAnchorDomain::SdkDvd, LiftAnchorKind::CodeEntry },
    { 0x801C9650u, "dvd_init",               "vj_game_adapter.hpp", LiftAnchorDomain::SdkDvd, LiftAnchorKind::CodeEntry },

    // ---- Dolphin SDK: VI ----
    { 0x801CD83Cu, "vi_init",                "vj_game_adapter.hpp", LiftAnchorDomain::SdkVi, LiftAnchorKind::CodeEntry },
    { 0x801CDCECu, "vi_wait_retrace",        "vj_game_adapter.hpp", LiftAnchorDomain::SdkVi, LiftAnchorKind::CodeEntry },
    { 0x801CE1B4u, "vi_configure",           "vj_game_adapter.hpp", LiftAnchorDomain::SdkVi, LiftAnchorKind::CodeEntry },
    { 0x801CEB0Cu, "vi_set_next_fb",         "vj_game_adapter.hpp", LiftAnchorDomain::SdkVi, LiftAnchorKind::CodeEntry },
    { 0x801CEBF4u, "vi_get_retrace_count",   "vj_game_adapter.hpp", LiftAnchorDomain::SdkVi, LiftAnchorKind::CodeEntry },

    // ---- Dolphin SDK: GX ----
    { 0x801E69DCu, "gx_init",                "vj_game_adapter.hpp", LiftAnchorDomain::SdkGx, LiftAnchorKind::CodeEntry },
    { 0x801E9F9Cu, "gx_draw_done",           "vj_game_adapter.hpp", LiftAnchorDomain::SdkGx, LiftAnchorKind::CodeEntry },
    { 0x801EA180u, "gx_set_draw_sync_cb",    "vj_game_adapter.hpp", LiftAnchorDomain::SdkGx, LiftAnchorKind::CodeEntry },
    { 0x801EA24Cu, "gx_set_draw_done_cb",    "vj_game_adapter.hpp", LiftAnchorDomain::SdkGx, LiftAnchorKind::CodeEntry },
    { 0x801EAF54u, "gx_copy_tex",            "vj_game_adapter.hpp", LiftAnchorDomain::SdkGx, LiftAnchorKind::CodeEntry },

    // ---- Dolphin SDK: Audio (AX / AI / AR) ----
    { 0x801D0BC0u, "ai_init_dma",            "vj_game_adapter.hpp", LiftAnchorDomain::SdkAudio, LiftAnchorKind::CodeEntry },
    { 0x801D157Cu, "ar_init",                "vj_game_adapter.hpp", LiftAnchorDomain::SdkAudio, LiftAnchorKind::CodeEntry },
    { 0x801D3288u, "ax_init",                "vj_game_adapter.hpp", LiftAnchorDomain::SdkAudio, LiftAnchorKind::CodeEntry },

    // ---- Dolphin SDK: PAD ----
    { 0x801CEF78u, "pad_clamp",              "vj_game_adapter.hpp", LiftAnchorDomain::SdkPad, LiftAnchorKind::CodeEntry },
    { 0x801CF8ECu, "pad_reset",              "vj_game_adapter.hpp", LiftAnchorDomain::SdkPad, LiftAnchorKind::CodeEntry },
    { 0x801CFAF0u, "pad_init",               "vj_game_adapter.hpp", LiftAnchorDomain::SdkPad, LiftAnchorKind::CodeEntry },
    { 0x801CFD08u, "pad_read",               "vj_game_adapter.hpp", LiftAnchorDomain::SdkPad, LiftAnchorKind::CodeEntry },

    // ---- Dolphin SDK: MTX ----
    { 0x801C8664u, "c_mtx_light_persp",      "vj_game_adapter.hpp", LiftAnchorDomain::SdkMtx, LiftAnchorKind::CodeEntry },
    { 0x801C87D8u, "c_mtx_perspective",      "vj_game_adapter.hpp", LiftAnchorDomain::SdkMtx, LiftAnchorKind::CodeEntry },
    { 0x801C88A8u, "c_mtx_ortho",            "vj_game_adapter.hpp", LiftAnchorDomain::SdkMtx, LiftAnchorKind::CodeEntry },

    // ---- Game Main Loop Pipeline (re_anchors_phase4_gameplay.json) ----
    { 0x8000AAD4u, "dat_loader",             "vj_game_adapter.hpp",             LiftAnchorDomain::GameMainLoop, LiftAnchorKind::CodeEntry },
    { 0x8000B480u, "dvd_aram_worker_poll",   "re_anchors_phase4_gameplay.json", LiftAnchorDomain::GameMainLoop, LiftAnchorKind::CodeEntry },
    { 0x800E1D58u, "main_loop_entry",        "re_anchors_phase4_gameplay.json", LiftAnchorDomain::GameMainLoop, LiftAnchorKind::CodeEntry },
    { 0x800E1E0Cu, "os_vi_mem_init",         "re_anchors_phase4_gameplay.json", LiftAnchorDomain::GameMainLoop, LiftAnchorKind::CodeEntry },
    { 0x800E21D4u, "xfb_swap_and_present",   "re_anchors_phase4_gameplay.json", LiftAnchorDomain::GameMainLoop, LiftAnchorKind::CodeEntry },
    { 0x800E2414u, "soft_reset_cleanup",     "re_anchors_phase4_gameplay.json", LiftAnchorDomain::GameMainLoop, LiftAnchorKind::CodeEntry },
    { 0x800E272Cu, "gx_frame_begin_vp",      "re_anchors_phase4_gameplay.json", LiftAnchorDomain::GameMainLoop, LiftAnchorKind::CodeEntry },
    { 0x800E28E8u, "scene_render_commit",    "re_anchors_phase4_gameplay.json", LiftAnchorDomain::GameMainLoop, LiftAnchorKind::CodeEntry },
    { 0x800E2960u, "post_render_overlay",    "re_anchors_phase4_gameplay.json", LiftAnchorDomain::GameMainLoop, LiftAnchorKind::CodeEntry },
    { 0x800E389Cu, "fiber_scheduler_tick",   "re_anchors_phase4_gameplay.json", LiftAnchorDomain::GameMainLoop, LiftAnchorKind::CodeEntry },
    { 0x800E39B4u, "register_root_fiber",    "re_anchors_phase4_gameplay.json", LiftAnchorDomain::GameMainLoop, LiftAnchorKind::CodeEntry },
    { 0x800E529Cu, "disc_and_reset_gate",    "re_anchors_phase4_gameplay.json", LiftAnchorDomain::GameMainLoop, LiftAnchorKind::CodeEntry },
    { 0x800E53F0u, "subsystem_init",         "re_anchors_phase4_gameplay.json", LiftAnchorDomain::GameMainLoop, LiftAnchorKind::CodeEntry },
    { 0x800F944Cu, "pad_poll_and_process",   "re_anchors_phase4_gameplay.json", LiftAnchorDomain::GameMainLoop, LiftAnchorKind::CodeEntry },
    { 0x80122FC0u, "audio_seq_tick",         "re_anchors_phase4_gameplay.json", LiftAnchorDomain::GameMainLoop, LiftAnchorKind::CodeEntry },
    { 0x801BBDC4u, "crt_runtime_preinit",    "re_anchors_phase4_gameplay.json", LiftAnchorDomain::GameMainLoop, LiftAnchorKind::CodeEntry },

    // ---- Game Title & Progressive Scan FSM (re_anchors_phase4_gameplay.json) ----
    { 0x8019ED38u, "state0_boot_card_load",  "re_anchors_phase4_gameplay.json", LiftAnchorDomain::GameTitleFsm, LiftAnchorKind::CodeEntry },
    { 0x8019EEA4u, "state1_title_dat_kick",  "re_anchors_phase4_gameplay.json", LiftAnchorDomain::GameTitleFsm, LiftAnchorKind::CodeEntry },
    { 0x8019EF4Cu, "state2_title_dat_wait",  "re_anchors_phase4_gameplay.json", LiftAnchorDomain::GameTitleFsm, LiftAnchorKind::CodeEntry },
    { 0x8019EFF0u, "state3_logo_intro",      "re_anchors_phase4_gameplay.json", LiftAnchorDomain::GameTitleFsm, LiftAnchorKind::CodeEntry },
    { 0x8019F2D0u, "state4_title_menu_in",   "re_anchors_phase4_gameplay.json", LiftAnchorDomain::GameTitleFsm, LiftAnchorKind::CodeEntry },
    { 0x8019F848u, "state5_title_menu_ui",   "re_anchors_phase4_gameplay.json", LiftAnchorDomain::GameTitleFsm, LiftAnchorKind::CodeEntry },
    { 0x8019FC1Cu, "state6_difficulty_pick", "re_anchors_phase4_gameplay.json", LiftAnchorDomain::GameTitleFsm, LiftAnchorKind::CodeEntry },
    { 0x801A5390u, "progressive_scan_fsm",   "vj_game_adapter.hpp",             LiftAnchorDomain::GameTitleFsm, LiftAnchorKind::CodeEntry },

    // ---- Game Camera & Built-in Font Hooks ----
    { 0x80003E6Cu, "camera_persp_builder",   "vj_game_adapter.hpp", LiftAnchorDomain::GameCameraFont, LiftAnchorKind::CodeEntry },
    { 0x8000BD8Cu, "font_2d_ortho_setup",    "vj_game_adapter.hpp", LiftAnchorDomain::GameCameraFont, LiftAnchorKind::CodeEntry },
    { 0x8000C1C8u, "font_tex_vtx_setup",     "vj_game_adapter.hpp", LiftAnchorDomain::GameCameraFont, LiftAnchorKind::CodeEntry },

    // ---- Game VFX Overlay & Pass Dispatchers ----
    { 0x801AA990u, "vfx_pass0_dispatcher",   "re_anchors_phase4_gameplay.json", LiftAnchorDomain::GameVfx, LiftAnchorKind::CodeEntry },
    { 0x801AAA30u, "vfx_pass1_dispatcher",   "re_anchors_phase4_gameplay.json", LiftAnchorDomain::GameVfx, LiftAnchorKind::CodeEntry },
    { 0x801AAAD0u, "vfx_pass2_dispatcher",   "re_anchors_phase4_gameplay.json", LiftAnchorDomain::GameVfx, LiftAnchorKind::CodeEntry },
    { 0x801AACE8u, "vfx_overlay_setup",      "vj_game_adapter.hpp",             LiftAnchorDomain::GameVfx, LiftAnchorKind::CodeEntry },

    // ---- Verified MEM1 Data & .rodata Anchors ----
    { 0x801F6880u, "persp_aspect_main_va",   "vj_game_adapter.hpp",             LiftAnchorDomain::GameDataGlobal, LiftAnchorKind::RodataConst },
    { 0x8020DD18u, "persp_aspect_light_va",  "vj_game_adapter.hpp",             LiftAnchorDomain::GameDataGlobal, LiftAnchorKind::RodataConst },
    { 0x8026F7A0u, "game_pad_array_va",      "vj_game_adapter.hpp",             LiftAnchorDomain::GameDataGlobal, LiftAnchorKind::DataGlobal },
    { 0x8026F7B4u, "port0_held_va",          "re_anchors_phase4_gameplay.json", LiftAnchorDomain::GameDataGlobal, LiftAnchorKind::DataGlobal },
    { 0x8026F7B8u, "port0_trig_va",          "re_anchors_phase4_gameplay.json", LiftAnchorDomain::GameDataGlobal, LiftAnchorKind::DataGlobal },
    { 0x8026F7BCu, "port0_release_va",       "re_anchors_phase4_gameplay.json", LiftAnchorDomain::GameDataGlobal, LiftAnchorKind::DataGlobal },
    { 0x8026F7C0u, "port0_repeat_va",        "re_anchors_phase4_gameplay.json", LiftAnchorDomain::GameDataGlobal, LiftAnchorKind::DataGlobal },
    { 0x802C6EF4u, "raw_pad_status_va",      "vj_game_adapter.hpp",             LiftAnchorDomain::GameDataGlobal, LiftAnchorKind::DataGlobal },
    { 0x8030C9A0u, "g_title_ctx_bss_va",     "re_anchors_phase4_gameplay.json", LiftAnchorDomain::GameDataGlobal, LiftAnchorKind::DataGlobal },
    { 0x80338F90u, "g_sys_ptr_va",           "re_anchors_phase4_gameplay.json", LiftAnchorDomain::GameDataGlobal, LiftAnchorKind::DataGlobal },
    { 0x80338F94u, "g_sys_flags_va",         "re_anchors_phase4_gameplay.json", LiftAnchorDomain::GameDataGlobal, LiftAnchorKind::DataGlobal }
}};

} // namespace

std::string_view lift_anchor_domain_to_string(LiftAnchorDomain domain) noexcept {
    switch (domain) {
        case LiftAnchorDomain::SdkOs:          return "SdkOs";
        case LiftAnchorDomain::SdkDvd:         return "SdkDvd";
        case LiftAnchorDomain::SdkVi:          return "SdkVi";
        case LiftAnchorDomain::SdkGx:          return "SdkGx";
        case LiftAnchorDomain::SdkAudio:       return "SdkAudio";
        case LiftAnchorDomain::SdkPad:         return "SdkPad";
        case LiftAnchorDomain::SdkMtx:         return "SdkMtx";
        case LiftAnchorDomain::GameMainLoop:   return "GameMainLoop";
        case LiftAnchorDomain::GameTitleFsm:   return "GameTitleFsm";
        case LiftAnchorDomain::GameCameraFont: return "GameCameraFont";
        case LiftAnchorDomain::GameVfx:        return "GameVfx";
        case LiftAnchorDomain::GameDataGlobal: return "GameDataGlobal";
        default:                               return "Unknown";
    }
}

std::string_view lift_anchor_kind_to_string(LiftAnchorKind kind) noexcept {
    switch (kind) {
        case LiftAnchorKind::CodeEntry:   return "CodeEntry";
        case LiftAnchorKind::DataGlobal:  return "DataGlobal";
        case LiftAnchorKind::RodataConst: return "RodataConst";
        default:                          return "Unknown";
    }
}

std::span<const LiftAnchorDescriptor> VjLiftMasterCatalog::all_descriptors() noexcept {
    return std::span<const LiftAnchorDescriptor>(kMasterCatalog.data(), kMasterCatalog.size());
}

const LiftAnchorDescriptor* VjLiftMasterCatalog::find_by_address(uint32_t ppc_va) noexcept {
    for (const auto& d : kMasterCatalog) {
        if (d.address == ppc_va) {
            return &d;
        }
    }
    return nullptr;
}

const LiftAnchorDescriptor* VjLiftMasterCatalog::find_by_name(std::string_view name) noexcept {
    for (const auto& d : kMasterCatalog) {
        if (d.name == name) {
            return &d;
        }
    }
    return nullptr;
}

std::vector<LiftAnchorDescriptor> VjLiftMasterCatalog::filter_by_domain(LiftAnchorDomain domain) {
    std::vector<LiftAnchorDescriptor> result;
    for (const auto& d : kMasterCatalog) {
        if (d.domain == domain) {
            result.push_back(d);
        }
    }
    return result;
}

size_t VjLiftMasterCatalog::register_all_code_entries(DecompDispatchRegistry& registry) {
    size_t count = 0u;
    for (const auto& d : kMasterCatalog) {
        if (d.kind == LiftAnchorKind::CodeEntry) {
            if (registry.register_known_entry_point(d.address, d.name)) {
                ++count;
            }
        }
    }
    return count;
}

LiftCatalogAuditSummary VjLiftMasterCatalog::audit_against_registry(
    const DecompDispatchRegistry& registry
) noexcept {
    LiftCatalogAuditSummary summary{};
    summary.total_descriptors = kMasterCatalog.size();

    for (size_t i = 0u; i < kMasterCatalog.size(); ++i) {
        const auto& d = kMasterCatalog[i];
        for (size_t j = 0u; j < i; ++j) {
            if (kMasterCatalog[j].address == d.address) {
                ++summary.duplicate_address_count;
                break;
            }
        }

        if (d.kind == LiftAnchorKind::CodeEntry) {
            ++summary.code_entry_count;
            if ((d.address & 3u) != 0u) {
                ++summary.unaligned_code_count;
            }
            if (d.address < kTextSectionStart || d.address >= kTextSectionEnd) {
                ++summary.out_of_text_code_count;
            }
            if (registry.is_known_entry_point(d.address)) {
                ++summary.verified_in_registry_count;
            } else {
                ++summary.missing_from_registry_count;
            }
        } else {
            ++summary.data_anchor_count;
        }
    }

    summary.passed = (summary.code_entry_count > 0u) &&
                     (summary.missing_from_registry_count == 0u) &&
                     (summary.unaligned_code_count == 0u) &&
                     (summary.out_of_text_code_count == 0u) &&
                     (summary.duplicate_address_count == 0u);
    return summary;
}

bool VjLiftMasterCatalog::audit_against_symbol_manifest_file(
    const std::filesystem::path& manifest_path,
    LiftCatalogAuditSummary& out_summary
) {
    DecompDispatchRegistry reg(kTextSectionStart, kTextSectionEnd);
    size_t loaded = 0u;
    if (!reg.load_symbol_manifest_file(manifest_path, loaded) || loaded == 0u) {
        out_summary = LiftCatalogAuditSummary{};
        return false;
    }
    out_summary = audit_against_registry(reg);
    return out_summary.passed;
}

bool VjLiftMasterCatalog::self_check_integrity() noexcept {
    for (size_t i = 0u; i < kMasterCatalog.size(); ++i) {
        const auto& d = kMasterCatalog[i];
        if (d.name.empty() || d.source_evidence.empty()) {
            return false;
        }
        if (d.address < vj::runtime::kGcRamBase ||
            d.address >= vj::runtime::kGcRamBase + vj::runtime::kGcRamSize) {
            return false;
        }
        if (d.kind == LiftAnchorKind::CodeEntry) {
            if ((d.address & 3u) != 0u || d.address < kTextSectionStart || d.address >= kTextSectionEnd) {
                return false;
            }
        }
        for (size_t j = i + 1u; j < kMasterCatalog.size(); ++j) {
            if (kMasterCatalog[j].address == d.address || kMasterCatalog[j].name == d.name) {
                return false;
            }
        }
    }
    return true;
}

} // namespace vj::decompiled
