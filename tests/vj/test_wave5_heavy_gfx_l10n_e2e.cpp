#include "decompiled/vj_decomp_checkpoint_save_codec.hpp"
#include "decompiled/vj_decomp_stage1_theater.hpp"
#include "decompiled/vj_decomp_stage7_finale.hpp"
#include "gfx/vj_color_lut_grading.hpp"
#include "gfx/vj_shadow_projection_pass.hpp"
#include "l10n/vj_l10n_atlas_batch_renderer.hpp"
#include "launcher/vj_launcher_accessibility_panel.hpp"
#include "launcher/vj_launcher_dpi_layout_solver.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check_true(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check_true(static_cast<bool>(expr), #expr, __LINE__)

} // namespace

int main() {
    using namespace vj::decompiled;
    using namespace vj::gfx;
    using namespace vj::l10n;
    using namespace vj::launcher;

    // ------------------------------------------------------------------------
    // 1. Stage 1 Theater playthrough progression
    // ------------------------------------------------------------------------
    VjDecompStage1Theater stage1;
    stage1.reset();
    VJ_CHECK(stage1.current_beat() == Stage1Beat::NotStarted);
    VJ_CHECK(stage1.start_episode());
    VJ_CHECK(stage1.current_beat() == Stage1Beat::MovieTheaterEntry);

    for (uint32_t f = 0u; f < 400u && !stage1.is_cleared(); ++f) {
        Stage1FrameInput in{};
        const Stage1Beat b = stage1.current_beat();
        if (b == Stage1Beat::CaptainBlueTutorialGate) {
            in.slow_active    = true;
            in.strike_pressed = (f % 3u == 0u);
        } else if (b == Stage1Beat::CitySixMachineTunnel) {
            in.mach_speed_active = true;
            in.fire_cannon       = true;
            in.fire_missile      = (f % 5u == 0u);
        } else if (b == Stage1Beat::ChopperBossEncounter) {
            if (f % 10u == 0u) {
                stage1.trigger_chopper_missile_volley();
            }
            in.slow_active    = true;
            in.strike_pressed = true;
        }
        (void)stage1.step_frame(in);
    }

    VJ_CHECK(stage1.is_cleared());
    VJ_CHECK(!VjDecompStage1Theater::beat_to_string(stage1.current_beat()).empty());
    VJ_CHECK(!VjDecompStage1Theater::grade_to_string(stage1.clear_rating().overall_grade).empty());
    const Stage1StepSnapshot s1_snap = stage1.snapshot();
    VJ_CHECK(s1_snap.tutorial_gate.gate_unlocked);
    VJ_CHECK(s1_snap.six_machine.tunnel_completed);
    VJ_CHECK(s1_snap.chopper.defeated);

    // ------------------------------------------------------------------------
    // 2. Stage 7 Finale playthrough & post-campaign unlock propagation
    // ------------------------------------------------------------------------
    VjDecompStage7Finale stage7;
    stage7.reset();
    VJ_CHECK(stage7.start_finale(Stage7Difficulty::Adult, 0u));
    VJ_CHECK(stage7.current_beat() == Stage7Beat::OrbitalSpaceElevator);

    for (uint32_t f = 0u; f < 400u && !stage7.is_campaign_complete(); ++f) {
        Stage7FrameInput in{};
        const Stage7Beat b = stage7.current_beat();
        if (b == Stage7Beat::OrbitalSpaceElevator) {
            in.mach_speed_active = true;
        } else if (b == Stage7Beat::OmniSixSpaceMech) {
            if (f % 8u == 0u) {
                stage7.trigger_omni_six_barrage();
            }
            in.transform_six_majin = true;
            in.slow_active         = true;
            in.strike_pressed      = true;
        } else if (b == Stage7Beat::KingBlueFinale) {
            if (f % 8u == 0u) {
                stage7.trigger_king_blue_lightning();
            }
            in.slow_active    = true;
            in.zoom_active    = true;
            in.strike_pressed = true;
        }
        (void)stage7.step_frame(in);
    }

    VJ_CHECK(stage7.is_campaign_complete());
    VJ_CHECK(!VjDecompStage7Finale::beat_to_string(stage7.current_beat()).empty());
    const auto unlocks = stage7.unlock_propagation();
    VJ_CHECK(unlocks.v_rated_unlocked);
    VJ_CHECK((unlocks.difficulty_unlock_flags & kStage7UnlockVRatedBit) != 0u);

    // ------------------------------------------------------------------------
    // 3. Campaign Checkpoint Save Codec roundtrip & merge
    // ------------------------------------------------------------------------
    CkptSaveSlotData slot0{};
    slot0.slot_index            = 0u;
    slot0.hero                  = CkptSaveHero::Joe;
    slot0.cleared_episodes_mask = 0x7Fu; // Episodes 1..7 cleared
    slot0.v_watch_heart_level   = 8u;
    slot0.v_watch_vfx_level     = 8u;
    slot0.current_episode       = 7u;
    slot0.difficulty_flags      = kCkptFlagVRatedUnlocked;
    slot0.v_points              = s1_snap.v_points + 12000u;
    slot0.best_ranks[0]         = CkptSaveRank::V;
    slot0.best_ranks[6]         = CkptSaveRank::RainbowV;

    std::vector<uint8_t> encoded_slot;
    VJ_CHECK(VjDecompCheckpointSaveCodec::encode_slot(slot0, encoded_slot));
    VJ_CHECK(encoded_slot.size() == kCkptSaveRecordBytes);

    CkptSaveSlotData decoded_slot{};
    const auto dec_status = VjDecompCheckpointSaveCodec::decode_slot(encoded_slot, decoded_slot);
    VJ_CHECK(dec_status == CkptSaveDecodeStatus::Ok);
    VJ_CHECK(decoded_slot.cleared_episodes_mask == 0x7Fu);
    VJ_CHECK(decoded_slot.v_points == slot0.v_points);
    VJ_CHECK(decoded_slot.best_ranks[6] == CkptSaveRank::RainbowV);
    VJ_CHECK((decoded_slot.to_gsys_unlock_mask() & 0x01u) != 0u);

    // Corrupt 1 byte -> CRC mismatch
    encoded_slot[kCkptSaveHeaderBytes] ^= 0xFFu;
    VJ_CHECK(VjDecompCheckpointSaveCodec::decode_slot(encoded_slot, decoded_slot) == CkptSaveDecodeStatus::CrcMismatch);

    // High-watermark merge
    CkptSaveSlotData slot_alt = slot0;
    slot_alt.best_ranks[0] = CkptSaveRank::RainbowV;
    slot_alt.difficulty_flags |= kCkptFlagUltraVRated;
    const auto merged = VjDecompCheckpointSaveCodec::merge_slots(slot0, slot_alt);
    VJ_CHECK(merged.best_ranks[0] == CkptSaveRank::RainbowV);
    VJ_CHECK((merged.difficulty_flags & kCkptFlagUltraVRated) != 0u);

    // ------------------------------------------------------------------------
    // 4. Shadow Projection Widescreen 4:3 -> 16:9 -> 21:9 UV parity
    // ------------------------------------------------------------------------
    VjShadowProjectionPass shadow_pass;
    shadow_pass.reset();

    ShadowProjFrustum frustum{};
    frustum.fovy_deg    = 45.0f;
    frustum.base_aspect = kShadowProjBaseAspect4x3;
    frustum.kind        = ShadowProjKind::WorldCharacterShadow;

    const auto mtx_4x3  = shadow_pass.build_light_perspective(frustum, kShadowProjBaseAspect4x3);
    const auto mtx_16x9 = shadow_pass.build_light_perspective(frustum, kShadowProjAspect16x9);
    const auto mtx_21x9 = shadow_pass.build_light_perspective(frustum, kShadowProjAspect21x9);

    const auto uv_4x3  = VjShadowProjectionPass::project_point_uv(mtx_4x3,  1.25f, -0.75f, -10.0f);
    const auto uv_16x9 = VjShadowProjectionPass::project_point_uv(mtx_16x9, 1.25f, -0.75f, -10.0f);
    const auto uv_21x9 = VjShadowProjectionPass::project_point_uv(mtx_21x9, 1.25f, -0.75f, -10.0f);
    VJ_CHECK(uv_4x3.valid && uv_16x9.valid && uv_21x9.valid);
    VJ_CHECK(VjShadowProjectionPass::uv_within_parity(uv_4x3, uv_16x9, 1e-4f));
    VJ_CHECK(VjShadowProjectionPass::uv_within_parity(uv_4x3, uv_21x9, 1e-4f));
    VJ_CHECK(shadow_pass.stats().matrices_built >= 3ull);

    // ------------------------------------------------------------------------
    // 5. Slow / Mach Speed 16x16x16 3D Color LUT Grading
    // ------------------------------------------------------------------------
    VjColorLutGrading lut_grader;
    lut_grader.reset();
    VJ_CHECK(lut_grader.preset_lut(ColorLutPreset::Normal).size() == kColorLutEntryCount);
    VJ_CHECK(lut_grader.preset_lut(ColorLutPreset::Slow).size() == kColorLutEntryCount);
    VJ_CHECK(lut_grader.preset_lut(ColorLutPreset::MachSpeed).size() == kColorLutEntryCount);

    const ColorLutRgb sample_rgb{0.8f, 0.4f, 0.2f};
    const auto normal_out = lut_grader.grade_color(sample_rgb);

    lut_grader.set_target_preset(ColorLutPreset::Slow, 4.0f);
    for (int i = 0; i < 4; ++i) {
        lut_grader.step_frame();
    }
    const auto slow_out = lut_grader.grade_color(sample_rgb);
    VJ_CHECK(lut_grader.current_params().target_preset == ColorLutPreset::Slow);
    VJ_CHECK(lut_grader.current_params().transition_alpha >= 0.99f);
    VJ_CHECK(std::fabs(slow_out.r - normal_out.r) + std::fabs(slow_out.g - normal_out.g) +
             std::fabs(slow_out.b - normal_out.b) > 0.01f);

    lut_grader.set_target_preset(ColorLutPreset::MachSpeed, 2.0f);
    lut_grader.step_frame();
    lut_grader.step_frame();
    const auto mach_out = lut_grader.grade_color(sample_rgb);
    VJ_CHECK(mach_out.r >= 0.0f && mach_out.r <= 1.0f);
    VJ_CHECK(!VjColorLutGrading::preset_to_string(ColorLutPreset::MachSpeed).empty());

    // ------------------------------------------------------------------------
    // 6. GPU L10n Atlas 3-Layer Quad Batch Renderer
    // ------------------------------------------------------------------------
    AtlasBatchConfig l10n_cfg{};
    l10n_cfg.viewport_w       = 1920.0f;
    l10n_cfg.viewport_h       = 1080.0f;
    l10n_cfg.emit_drop_shadow = true;
    l10n_cfg.emit_ink_outline = true;

    VjL10nAtlasBatchRenderer atlas_renderer(l10n_cfg);
    AtlasBatchItemInput item{};
    item.origin_x     = 120.0f;
    item.origin_y     = 900.0f;
    item.fill_rgba    = 0xFFD21EFFu;
    item.outline_rgba = 0x101014FFu;
    item.shadow_rgba  = 0x000000B0u;
    item.glyphs.push_back(AtlasBatchGlyphInput{0x53D8u, 0.0f, 0.0f, 0.25f, 0.25f, 24.0f, 28.0f, 26.0f});
    item.glyphs.push_back(AtlasBatchGlyphInput{0x8EABu, 0.25f, 0.0f, 0.50f, 0.25f, 24.0f, 28.0f, 26.0f});

    const auto batch = atlas_renderer.build_batch({item});
    VJ_CHECK(batch.shadow_quad_count == 2u);
    VJ_CHECK(batch.outline_quad_count == 2u);
    VJ_CHECK(batch.fill_quad_count == 2u);
    VJ_CHECK(batch.vertices.size() == 24u); // 6 quads * 4 verts
    VJ_CHECK(batch.indices.size() == 36u);  // 6 quads * 6 indices
    VJ_CHECK(batch.vertices.front().layer == AtlasBatchLayer::DropShadow);
    VJ_CHECK(batch.vertices.back().layer == AtlasBatchLayer::ForegroundFill);

    // ------------------------------------------------------------------------
    // 7. 200% DPI (192 DPI) Static Launcher Layout Solver + Accessibility Panel (DEC-004)
    // ------------------------------------------------------------------------
    constexpr auto dpi_comp  = VjLauncherDpiLayoutSolver::static_compliance();
    constexpr auto a11y_comp = VjLauncherAccessibilityPanel::static_compliance();
    VJ_CHECK(dpi_comp.zero_motion_static_only && !dpi_comp.uses_timers && !dpi_comp.uses_animations);
    VJ_CHECK(a11y_comp.zero_motion_static_only && !a11y_comp.uses_timers && !a11y_comp.uses_animations);

    VjLauncherDpiLayoutSolver dpi_solver;
    VJ_CHECK(VjLauncherDpiLayoutSolver::dpi_to_percent(192u) == 200u);
    const auto specs = VjLauncherDpiLayoutSolver::default_comic_grid_specs();
    VJ_CHECK(!specs.empty());

    const auto solved = dpi_solver.solve_layout(960, 600, 192u, specs);
    VJ_CHECK(solved.clamped_dpi == 192u);
    VJ_CHECK(solved.scale_percent == 200u);
    VJ_CHECK(solved.canvas_rect.width == 1920 && solved.canvas_rect.height == 1200);
    VJ_CHECK(solved.zero_pairwise_overlap);
    VJ_CHECK(solved.all_within_canvas);

    VjLauncherAccessibilityPanel a11y;
    a11y.reset_defaults();
    a11y.set_subtitle_scale_percent(140u);
    a11y.set_high_contrast_bubbles(true);
    a11y.set_contrast_preset(A11yContrastPreset::HighContrastYellowOnBlack);
    a11y.set_flash_dampen_level(A11yFlashDampenLevel::StrictPhotosensitive);
    VJ_CHECK(a11y.preferences().subtitle_scale_percent == 140u);
    VJ_CHECK(a11y.dampen_strobe_flash(1.0f) < 0.5f);
    const auto swatch = a11y.resolve_comic_swatch();
    VJ_CHECK(swatch.wcag_contrast >= 7.0f);

    std::cout << "work86 test_wave5_heavy_gfx_l10n_e2e: "
              << g_assertions << " assertions, " << g_failures << " failures\n";
    return (g_failures == 0 && g_assertions >= 45) ? 0 : 1;
}
