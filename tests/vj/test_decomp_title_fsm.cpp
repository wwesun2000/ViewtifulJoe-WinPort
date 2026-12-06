// ============================================================================
// Viewtiful Joe WinPort — Headless Unit Tests for TitleFsmDecoder
// Verifies packed state codes 0x05000000, 0x06030000, 0x06060000 and
// g_sys+0xD4 difficulty unlock bitmask (0x01 / 0x02).
// ============================================================================

#include "decompiled/vj_decomp_title_fsm.hpp"

#include <cstdlib>
#include <iostream>

namespace {

int g_failures = 0;

void check_impl(bool condition, const char* expr, int line) {
    if (!condition) {
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
        ++g_failures;
    }
}

#define VJ_CHECK(expr) check_impl((expr), #expr, __LINE__)

using namespace vj::decompiled;

void test_verified_state_codes() {
    // 0x05000000: Title Menu Interactive
    const DecodedTitleFsmState s5 = TitleFsmDecoder::decode_packed_word(0x05000000u, 0x00u);
    VJ_CHECK(s5.major_stage == TitleMajorStage::TitleMenuInteractive);
    VJ_CHECK(s5.sub_state == 0);
    VJ_CHECK(s5.accepting_menu_input);
    VJ_CHECK(!s5.difficulty_launching);
    VJ_CHECK(s5.stage_label == "5_title_menu_interactive");

    // 0x06030000: Difficulty Select interactive cursor state
    const DecodedTitleFsmState s63 = TitleFsmDecoder::decode_packed_word(0x06030000u, 0x01u);
    VJ_CHECK(s63.major_stage == TitleMajorStage::DifficultySelect);
    VJ_CHECK(s63.sub_state == 3);
    VJ_CHECK(s63.accepting_menu_input);
    VJ_CHECK(!s63.difficulty_launching);
    VJ_CHECK(s63.unlocks.layout_tier == 3u);
    VJ_CHECK(s63.unlocks.v_rated_unlocked);
    VJ_CHECK(!s63.unlocks.ultra_v_unlocked);

    // 0x06060000: Difficulty Select confirmed -> launch Stage 1
    const DecodedTitleFsmState s66 = TitleFsmDecoder::decode_packed_word(0x06060000u, 0x02u);
    VJ_CHECK(s66.major_stage == TitleMajorStage::DifficultySelect);
    VJ_CHECK(s66.sub_state == 6);
    VJ_CHECK(!s66.accepting_menu_input);
    VJ_CHECK(s66.difficulty_launching);
    VJ_CHECK(s66.unlocks.layout_tier == 7u);
    VJ_CHECK(s66.unlocks.v_rated_unlocked);
    VJ_CHECK(s66.unlocks.ultra_v_unlocked);
    VJ_CHECK(s66.unlocks.selectable_options.size() == 5u);
}

void test_stateful_observer_and_prog_scan_transitions() {
    TitleFsmDecoder dec{};

    RawTitleCtxHeader boot{};
    boot.major_state = 0;
    boot.sub_state = 1;
    boot.prog_scan_state = 1u;
    boot.prog_scan_cursor = 1u;
    const DecodedTitleFsmState d0 = dec.observe(boot);
    VJ_CHECK(d0.major_stage == TitleMajorStage::BootProgScan);
    VJ_CHECK(d0.prog_scan == ProgScanPromptState::PromptVisible);

    RawTitleCtxHeader ent{};
    ent.major_state = 4;
    ent.sub_state = 0;
    ent.title_menu_phase = 10;
    const DecodedTitleFsmState d4 = dec.observe(ent);
    VJ_CHECK(d4.major_stage == TitleMajorStage::TitleMenuEntrance);
    VJ_CHECK(d4.menu_phase == TitleMenuPhase::FastForward);

    (void)dec.observe(TitleFsmDecoder::unpack_header_be(0x05000000u, 0x00u));
    (void)dec.observe(TitleFsmDecoder::unpack_header_be(0x06030000u, 0x01u));
    (void)dec.observe(TitleFsmDecoder::unpack_header_be(0x06060000u, 0x02u));

    VJ_CHECK(dec.transitions().size() == 4u);
    for (const TitleFsmTransition& tr : dec.transitions()) {
        VJ_CHECK(tr.is_forward_step);
    }

    dec.reset();
    VJ_CHECK(!dec.has_observed());
    VJ_CHECK(dec.transitions().empty());
}

} // namespace

int main() {
    test_verified_state_codes();
    test_stateful_observer_and_prog_scan_transitions();

    if (g_failures != 0) {
        std::cerr << "test_decomp_title_fsm FAILED with " << g_failures << " failure(s).\n";
        return EXIT_FAILURE;
    }

    std::cout << "test_decomp_title_fsm PASSED (all 2 test suites).\n";
    return EXIT_SUCCESS;
}
