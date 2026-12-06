#include "decompiled/vj_lift_sdk_gx_perf_pixel_stubs.hpp"

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <string_view>
#include <unordered_map>

namespace {

int g_checks_passed = 0;
int g_checks_failed = 0;

void expect_true(bool cond, const char* msg) {
    if (cond) {
        ++g_checks_passed;
    } else {
        ++g_checks_failed;
        std::cerr << "[FAIL] " << msg << "\n";
    }
}

struct MockDispatchRegistry {
    std::unordered_map<uint32_t, std::string_view> entries;
    std::unordered_map<uint32_t, vj::decompiled::LiftedDispatchFn> handlers;

    bool register_known_entry_point(uint32_t va, std::string_view name) {
        entries[va] = name;
        return true;
    }

    vj::decompiled::DispatchRegisterStatus register_handler(
        uint32_t va,
        std::string_view,
        vj::decompiled::LiftedDispatchFn fn,
        bool
    ) {
        if (!fn) return vj::decompiled::DispatchRegisterStatus::NullHandler;
        if ((va & 3u) != 0u) return vj::decompiled::DispatchRegisterStatus::UnalignedAddress;
        if (entries.find(va) == entries.end()) return vj::decompiled::DispatchRegisterStatus::NonEntryHookRejected;
        handlers[va] = fn;
        return vj::decompiled::DispatchRegisterStatus::Ok;
    }
};

struct MockGxShadowSink {
    std::unordered_map<uint8_t, uint32_t> bp_regs;
    void write_bp_reg(uint8_t reg, uint32_t val) noexcept {
        bp_regs[reg] = val;
    }
};

} // namespace

int main() {
    using namespace vj::decompiled;

    VjLiftSdkGxPerfPixelStubs gx;

    // 1. Verify all 23 symbol table entries are aligned and within .text
    expect_true(VjLiftSdkGxPerfPixelStubs::symbol_table().size() == 23u, "symbol_table has 23 verified SDK entries");
    bool all_valid = true;
    for (const auto& s : VjLiftSdkGxPerfPixelStubs::symbol_table()) {
        if ((s.ppc_va & 3u) != 0u || s.ppc_va < kGxPerfPixelTextStart || s.ppc_va >= kGxPerfPixelTextEnd || s.handler == nullptr) {
            all_valid = false;
        }
    }
    expect_true(all_valid, "all 23 symbol addresses are 4-byte aligned in GVFJ08 .text");

    // 2. GXInit non-break rules: preserves FIFO binding when re-initialized with 0
    gx.gx_init(0x80200000u, 0x00040000u);
    expect_true(gx.initialized(), "GXInit marks initialized");
    expect_true(gx.fifo_base() == 0x80200000u && gx.fifo_size() == 0x00040000u, "GXInit stores FIFO base and size");
    gx.gx_init(0u, 0u);
    expect_true(gx.fifo_base() == 0x80200000u && gx.fifo_size() == 0x00040000u, "GXInit non-break preserves active FIFO");

    // 3. Default CMODE0 / ZMODE / PE_CONTROL state after __GXInitGX
    expect_true(gx.cmode0().color_update && gx.cmode0().alpha_update, "default color and alpha update enabled");
    expect_true(gx.cmode0().dither && !gx.cmode0().blend_enable, "default dither enabled and blend disabled");
    expect_true(gx.zmode().test_enable && gx.zmode().func == 3u && gx.zmode().update_enable, "default ZMODE is LEQUAL + write");
    expect_true(gx.pixel_control().zcomp_before_tex, "default ZCompLoc is early-Z (before tex)");

    // 4. BP CMODE0 bit-level parity: GXSetBlendMode + ColorUpdate + AlphaUpdate + Dither
    gx.gx_set_blend_mode(GxBlendMode::Blend, 4u, 5u, 3u);
    expect_true(gx.cmode0().blend_enable && !gx.cmode0().subtract && !gx.cmode0().logicop_enable, "Blend mode flags set");
    expect_true(((gx.cmode0().raw >> 0u) & 1u) == 1u, "CMODE0 bit0 blend_enable");
    expect_true(((gx.cmode0().raw >> 5u) & 7u) == 5u, "CMODE0 bits5..7 dst_factor=INVSRCALPHA");
    expect_true(((gx.cmode0().raw >> 8u) & 7u) == 4u, "CMODE0 bits8..10 src_factor=SRCALPHA");

    gx.gx_set_blend_mode(GxBlendMode::Subtract, 1u, 1u, 0u);
    expect_true(gx.cmode0().blend_enable && gx.cmode0().subtract, "Subtract mode sets bit0 and bit11");
    expect_true(((gx.cmode0().raw >> 11u) & 1u) == 1u, "CMODE0 bit11 subtract");

    gx.gx_set_color_update(false);
    gx.gx_set_alpha_update(false);
    gx.gx_set_dither(false);
    expect_true(((gx.cmode0().raw >> 2u) & 7u) == 0u, "CMODE0 bits2..4 cleared when dither/color/alpha disabled");

    // 5. CMODE1 DstAlpha parity
    gx.gx_set_dst_alpha(true, 0xA5u);
    expect_true(gx.cmode1().const_alpha_enable && gx.cmode1().const_alpha == 0xA5u, "CMODE1 const alpha state");
    expect_true(gx.cmode1().raw == 0x01A5u, "CMODE1 raw mask matches 0x01A5");

    // 6. ZMODE & PE_CONTROL parity
    gx.gx_set_z_mode(true, 6u, false); // GEQUAL, no write
    expect_true(gx.zmode().raw == ((1u) | (6u << 1u)), "ZMODE raw mask matches test=1, func=GEQUAL, update=0");
    gx.gx_set_z_comp_loc(false);
    gx.gx_set_pixel_fmt(1u, 2u); // RGBA6_Z24, MID
    expect_true(gx.pixel_control().pe_control_raw == (1u | (2u << 3u)), "PE_CONTROL raw mask matches RGBA6_Z24 + MID + late-Z");

    // 7. FieldMask & FieldMode parity
    gx.gx_set_field_mask(false, true);
    expect_true(gx.pixel_control().field_mask_raw == 1u, "FieldMask even=1 odd=0 => 0x1");
    gx.gx_set_field_mode(true, true);
    expect_true(gx.pixel_control().field_mode && gx.pixel_control().half_aspect, "FieldMode tracks field + half_aspect");

    // 8. Fog & FogRangeAdj parity
    gx.gx_set_fog(GxFogKind::PerspLin, 10.0f, 110.0f, 1.0f, 500.0f, 0x12u, 0x34u, 0x56u, 0xFFu);
    expect_true(gx.fog().fog_type == GxFogKind::PerspLin, "Fog type PerspLin stored");
    expect_true(gx.fog().bp_f2 == 0x00123456u, "Fog color BP 0xF2 encodes RGB 0x123456");
    expect_true(((gx.fog().bp_f1 >> 21u) & 7u) == 2u, "Fog BP 0xF1 encodes fog type in bits 21..23");

    std::array<uint16_t, 10> adj_tbl{{256u, 260u, 270u, 285u, 300u, 320u, 340u, 360u, 380u, 400u}};
    gx.gx_set_fog_range_adj(true, 320u, adj_tbl);
    expect_true(gx.fog().range_adj_enable && gx.fog().range_adj_center == 320u, "FogRangeAdj enabled with center=320");

    // 9. GXAttr.o parity
    gx.gx_set_vcd(0x00001234u, 0x00005678u);
    expect_true(gx.attr().vcd_lo == 0x1234u && gx.attr().vcd_hi == 0x5678u && !gx.attr().vcd_dirty, "__GXSetVCD updates VCD");
    gx.gx_clear_vtx_desc();
    expect_true(gx.attr().vcd_lo == 0u && gx.attr().vcd_hi == 0u && gx.attr().vcd_dirty, "GXClearVtxDesc clears VCD and marks dirty");
    gx.gx_xf_vtx_specs(2u, 1u, 4u);
    expect_true(gx.attr().xf_vtx_specs == (2u | (1u << 2u) | (4u << 4u)), "__GXXfVtxSpecs packs color/normal/tex counts");
    gx.gx_set_array(9u, 0x80300000u, 12u);
    expect_true(gx.attr().array_base[9] == 0x00300000u && gx.attr().array_stride[9] == 12u, "GXSetArray masks physical base and stores stride");
    gx.gx_invalidate_vtx_cache();
    expect_true(gx.attr().vtx_cache_invalidations == 1ull, "GXInvalidateVtxCache increments counter");
    gx.gx_set_num_tex_gens(12u);
    expect_true(gx.attr().num_tex_gens == 8u, "GXSetNumTexGens clamps to hardware max 8");

    // 10. GXPerf.o & GXStubs.o parity
    gx.record_perf_sample(100u, 200u, 300u, 400u);
    gx.gx_clear_gp_metric();
    expect_true(gx.perf().gp0_metric_val == 0u && gx.perf().vcache_metric == 0u, "GXClearGPMetric zeroes all perf counters");
    gx.gx_set_range_stub(0.25f, 320.0f);
    expect_true(std::fabs(gx.stub_near_z() - 0.25f) < 1e-5f && std::fabs(gx.stub_fg_side_x() - 320.0f) < 1e-5f, "__GXSetRange records safe parameters");

    // 11. Replay BP writes to shadow sink
    MockGxShadowSink shadow_sink;
    const size_t replayed = gx.replay_bp_writes_to(shadow_sink);
    expect_true(replayed > 0u && shadow_sink.bp_regs[0x41u] == gx.cmode0().raw, "BP replay delivers exact CMODE0 register");
    expect_true(shadow_sink.bp_regs[0x40u] == gx.zmode().raw, "BP replay delivers exact ZMODE register");

    // 12. Dispatch safety & registry integration (Zero Non-Entry Hook Rule)
    MockDispatchRegistry mock_reg;
    const size_t reg_count = gx.register_into(mock_reg, true);
    expect_true(reg_count == 23u, "register_into registers all 23 verified SDK handlers");

    int32_t rc = -1;
    expect_true(gx.dispatch(kAddrGxSetColorUpdate, 1u, 0u, rc) == DispatchRegisterStatus::Ok && rc == 0 && gx.cmode0().color_update,
                "dispatch GXSetColorUpdate succeeds");
    expect_true(gx.dispatch(kAddrGxSetZMode + 2u, 0u, 0u, rc) == DispatchRegisterStatus::UnalignedAddress,
                "dispatch rejects unaligned address");
    expect_true(gx.dispatch(0x80000100u, 0u, 0u, rc) == DispatchRegisterStatus::OutOfTextSection,
                "dispatch rejects out-of-text address");
    expect_true(gx.dispatch(kAddrGxSetZMode + 4u, 0u, 0u, rc) == DispatchRegisterStatus::NonEntryHookRejected,
                "dispatch rejects non-entry mid-function address");
    expect_true(gx.dispatch(kAddrGxShutdown, 0u, 0u, rc) == DispatchRegisterStatus::Ok && gx.shutdown_called(),
                "dispatch __GXShutdown succeeds");

    std::cout << "work21 test_lift_sdk_gx_perf_pixel_stubs: "
              << g_checks_passed << " passed, " << g_checks_failed << " failed.\n";
    return g_checks_failed == 0 ? 0 : 1;
}
