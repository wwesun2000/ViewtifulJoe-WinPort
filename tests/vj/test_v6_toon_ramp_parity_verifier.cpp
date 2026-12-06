#include "../../src/gfx/vj_v6_toon_ramp_parity_verifier.hpp"

#include <array>
#include <cassert>
#include <iostream>

namespace {

std::array<float, vj::kVjV6ToonRampWidth> make_cel_ramp_lut() {
    std::array<float, vj::kVjV6ToonRampWidth> lut{};
    for (size_t i = 0u; i < lut.size(); ++i) {
        if (i < 20u) lut[i] = 0.25f;
        else if (i < 44u) lut[i] = 0.65f;
        else lut[i] = 1.00f;
    }
    return lut;
}

void test_all_four_invariants_pass() {
    const auto lut = make_cel_ramp_lut();
    vj::VjV6ToonRampInput toon_in{};
    toon_in.xf_light_diffuse = {0.35f, 0.20f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    const auto toon_ref = vj::VjV6ToonRampParityVerifier::evaluate_toon_ramp_cpu(toon_in, lut);
    assert(toon_ref.r > 0.60f && toon_ref.r < 0.70f);

    vj::VjV6Env0ReplaceInput env0_in{};
    const auto env0_ref = vj::VjV6ToonRampParityVerifier::evaluate_env0_replace_cpu(env0_in);
    assert(env0_ref.r > 0.80f); // Not darkened by ras_color

    vj::VjV6Cmode0ZmodeInput cmode{};
    vj::VjV6EfbCopyRegion efb{};

    const auto rep = vj::VjV6ToonRampParityVerifier::verify_all_invariants(
        toon_in, lut, toon_ref, toon_ref,
        env0_in, env0_ref, env0_ref,
        cmode, cmode,
        efb, efb
    );
    assert(rep.overall_passed);
    assert(rep.overall_max_channel_error < 1e-6f);
}

void test_regression_detection() {
    const auto lut = make_cel_ramp_lut();
    vj::VjV6ToonRampInput toon_in{};
    toon_in.xf_light_diffuse = {0.80f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    const auto toon_ref = vj::VjV6ToonRampParityVerifier::evaluate_toon_ramp_cpu(toon_in, lut);

    vj::VjV6Env0ReplaceInput env0_in{};
    const auto env0_ref = vj::VjV6ToonRampParityVerifier::evaluate_env0_replace_cpu(env0_in);
    const vj::VjV6RgbaF32 darkened{0.12f, 0.04f, 0.03f, 1.0f};

    vj::VjV6Cmode0ZmodeInput cmode{};
    vj::VjV6EfbCopyRegion bad_efb{};
    bad_efb.src_w = 514u; // Exceeds 512 EFB width

    const auto rep = vj::VjV6ToonRampParityVerifier::verify_all_invariants(
        toon_in, lut, toon_ref, toon_ref,
        env0_in, env0_ref, darkened,
        cmode, cmode,
        bad_efb, bad_efb
    );
    assert(!rep.overall_passed);
    assert(!rep.env0_replace_mode.passed);
    assert(!rep.pre_hud_efb_copy.passed);
}

} // namespace

int main() {
    test_all_four_invariants_pass();
    test_regression_detection();
    std::cout << "[PASS] test_v6_toon_ramp_parity_verifier (all assertions passed)\n";
    return 0;
}
