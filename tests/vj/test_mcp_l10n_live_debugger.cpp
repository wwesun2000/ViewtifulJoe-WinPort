#include "../../src/runtime/vj_mcp_l10n_live_debugger.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check((expr), #expr)

} // namespace

int main() {
    using namespace vj::mcp;

    const L10nDbgSafeBox safe{32.0f, 16.0f, 608.0f, 464.0f};
    VjMcpL10nLiveDebugger dbg(safe, 32u);

    // 1. DEC-022 StylizedArtSkip rejections
    L10nDbgSubmission s_new{};
    s_new.frame_index    = 1u;
    s_new.kind           = L10nDbgItemKind::Callout;
    s_new.raw_key        = "  new   game ";
    s_new.localized_text = "New Game";
    auto e_new = dbg.record_submission(s_new);
    VJ_CHECK(!e_new.emitted);
    VJ_CHECK(e_new.skip_reason == L10nDbgSkipReason::StylizedArtSkip);

    L10nDbgSubmission s_start{};
    s_start.frame_index    = 2u;
    s_start.kind           = L10nDbgItemKind::Callout;
    s_start.raw_key        = "PRESS START";
    s_start.localized_text = "Press Start";
    auto e_start = dbg.record_submission(s_start);
    VJ_CHECK(!e_start.emitted);
    VJ_CHECK(e_start.skip_reason == L10nDbgSkipReason::StylizedArtSkip);

    L10nDbgSubmission s_sweet{};
    s_sweet.frame_index    = 3u;
    s_sweet.kind           = L10nDbgItemKind::Callout;
    s_sweet.raw_key        = "SWEET MODE";
    s_sweet.localized_text = "Sweet Mode";
    auto e_sweet = dbg.record_submission(s_sweet);
    VJ_CHECK(!e_sweet.emitted);
    VJ_CHECK(e_sweet.skip_reason == L10nDbgSkipReason::StylizedArtSkip);

    // Custom stylized art token
    dbg.add_stylized_art_token("KIDS MODE");
    VJ_CHECK(dbg.is_stylized_art_token("kids mode"));

    // 2. Empty payload rejection
    L10nDbgSubmission s_empty{};
    s_empty.frame_index    = 4u;
    s_empty.raw_key        = "menu_empty";
    s_empty.localized_text = "";
    auto e_empty = dbg.record_submission(s_empty);
    VJ_CHECK(!e_empty.emitted);
    VJ_CHECK(e_empty.skip_reason == L10nDbgSkipReason::EmptyPayload);

    // 3. Multi-page <04> dialogue tracking & page cursor clamping
    L10nDbgSubmission s_dlg{};
    s_dlg.frame_index        = 10u;
    s_dlg.kind               = L10nDbgItemKind::Dialogue;
    s_dlg.raw_key            = "ep1_intro";
    s_dlg.localized_text     = "Page1<04>Page2<04>Page3";
    s_dlg.requested_page_idx = 0u;
    s_dlg.requested_x        = 40.0f;
    s_dlg.requested_y        = 360.0f;
    s_dlg.box_width          = 500.0f;
    s_dlg.box_height         = 80.0f;
    auto e_dlg = dbg.record_submission(s_dlg);
    VJ_CHECK(e_dlg.emitted);
    VJ_CHECK(e_dlg.total_pages == 3u);
    VJ_CHECK(e_dlg.active_page_index == 0u);
    VJ_CHECK(!e_dlg.page_clamped);
    VJ_CHECK(!e_dlg.clamped_to_safebox);
    VJ_CHECK(!e_dlg.overflow_alert);

    VJ_CHECK(dbg.active_total_pages() == 3u);
    VJ_CHECK(dbg.advance_active_page());
    VJ_CHECK(dbg.active_page_cursor() == 1u);
    VJ_CHECK(dbg.advance_active_page());
    VJ_CHECK(dbg.active_page_cursor() == 2u);
    VJ_CHECK(!dbg.advance_active_page()); // at last page

    // Out-of-range page index clamps cleanly
    s_dlg.requested_page_idx = 99u;
    auto e_dlg_clamp = dbg.record_submission(s_dlg);
    VJ_CHECK(e_dlg_clamp.page_clamped);
    VJ_CHECK(e_dlg_clamp.active_page_index == 2u);

    // 4. Safe-box clamping delta & bounding-box overflow alert
    L10nDbgSubmission s_ovf{};
    s_ovf.frame_index    = 12u;
    s_ovf.kind           = L10nDbgItemKind::Callout;
    s_ovf.raw_key        = "HENSHIN_A_GO_GO";
    s_ovf.localized_text = "Henshin!";
    s_ovf.requested_x    = 4.0f;   // < safe.left (32.0) -> +28.0 delta
    s_ovf.requested_y    = 450.0f; // 450 + 40 > 464 -> clamped to 424 (-26.0 delta)
    s_ovf.box_width      = 120.0f;
    s_ovf.box_height     = 40.0f;
    auto e_ovf = dbg.record_submission(s_ovf);
    VJ_CHECK(e_ovf.emitted);
    VJ_CHECK(e_ovf.clamped_to_safebox);
    VJ_CHECK(e_ovf.overflow_alert);
    VJ_CHECK(std::fabs(e_ovf.clamped_x - 32.0f) < 0.01f);
    VJ_CHECK(std::fabs(e_ovf.clamped_y - 424.0f) < 0.01f);
    VJ_CHECK(std::fabs(e_ovf.delta_x - 28.0f) < 0.01f);
    VJ_CHECK(std::fabs(e_ovf.delta_y - (-26.0f)) < 0.01f);

    // Box wider than safe box triggers overflow_alert even at safe.left
    L10nDbgSubmission s_wide{};
    s_wide.frame_index    = 13u;
    s_wide.kind           = L10nDbgItemKind::Dialogue;
    s_wide.raw_key        = "wide_banner";
    s_wide.localized_text = "Very wide subtitle";
    s_wide.requested_x    = 32.0f;
    s_wide.requested_y    = 32.0f;
    s_wide.box_width      = 600.0f; // safe width is 576
    s_wide.box_height     = 30.0f;
    auto e_wide = dbg.record_submission(s_wide);
    VJ_CHECK(e_wide.overflow_alert);

    // 5. Stats & JSON diagnostics export
    const auto st = dbg.stats();
    VJ_CHECK(st.stylized_art_skipped == 3ull);
    VJ_CHECK(st.empty_skipped == 1ull);
    VJ_CHECK(st.dialogues_emitted == 3ull);
    VJ_CHECK(st.callouts_emitted == 1ull);
    VJ_CHECK(st.overflow_alerts == 2ull);

    const std::string json = dbg.export_diagnostics_json(16u);
    VJ_CHECK(json.find("\"skip_reason\":\"StylizedArtSkip\"") != std::string::npos);
    VJ_CHECK(json.find("\"stylized_art_skipped\":3") != std::string::npos);
    VJ_CHECK(json.find("\"overflow_alert\":true") != std::string::npos);
    VJ_CHECK(json.find("\"delta_x\":28.00") != std::string::npos);

    dbg.reset();
    VJ_CHECK(dbg.events().empty());

    std::cout << "VjMcpL10nLiveDebugger tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
