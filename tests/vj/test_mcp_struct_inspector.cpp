#include "vj_mcp_struct_inspector.hpp"

#include <cmath>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check_impl(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::cerr << "FAIL line " << line << ": " << expr << "\n";
    }
}

#define VJ_EXPECT(expr) check_impl((expr), #expr, __LINE__)

void write_be32(std::vector<uint8_t>& mem, uint32_t vaddr, uint32_t val) {
    const uint32_t off = vaddr & 0x03FFFFFFu;
    mem[off + 0u] = static_cast<uint8_t>((val >> 24u) & 0xFFu);
    mem[off + 1u] = static_cast<uint8_t>((val >> 16u) & 0xFFu);
    mem[off + 2u] = static_cast<uint8_t>((val >> 8u) & 0xFFu);
    mem[off + 3u] = static_cast<uint8_t>(val & 0xFFu);
}

void write_be_f32(std::vector<uint8_t>& mem, uint32_t vaddr, float f) {
    uint32_t bits = 0u;
    std::memcpy(&bits, &f, sizeof(float));
    write_be32(mem, vaddr, bits);
}

void test_full_struct_decoding_and_json() {
    using namespace vj::mcp;
    using namespace vj::mcp::struct_insp_anchors;

    std::vector<uint8_t> mem1(kMem1SizeBytes, uint8_t{0});

    // Place synthetic g_sys at MEM1 + 0x00400000 and g_title_ctx at verified BSS offset
    const uint32_t g_sys_addr   = kMem1CachedBase | 0x00400000u;
    const uint32_t g_title_addr = kGTitleCtxBssAddr;

    write_be32(mem1, kGSysPtrAddr, g_sys_addr);
    write_be32(mem1, kGTitleCtxPtrAddr, g_title_addr);

    // Populate g_sys fields
    write_be_f32(mem1, g_sys_addr + kGSysOffViewportX, 0.0f);
    write_be_f32(mem1, g_sys_addr + kGSysOffViewportY, 0.0f);
    write_be_f32(mem1, g_sys_addr + kGSysOffViewportW, 640.0f);
    write_be_f32(mem1, g_sys_addr + kGSysOffViewportH, 480.0f);
    write_be32(mem1, g_sys_addr + kGSysOffMainLoopFrameCount, 4200u);
    write_be32(mem1, g_sys_addr + kGSysOffLastViRetraceCount, 4205u);
    write_be32(mem1, g_sys_addr + kGSysOffDifficultyUnlocks, kUnlockBitVRated | kUnlockBitUltraVRated);
    write_be32(mem1, g_sys_addr + kGSysOffVfxActiveBitmask, kVfxBitSlow | kVfxBitZoom);
    write_be_f32(mem1, g_sys_addr + kGSysOffCameraFovyDeg, 45.5f);

    // Populate g_title_ctx fields
    const uint32_t t_off = g_title_addr & 0x03FFFFFFu;
    mem1[t_off + kTitleOffMajorState]      = 3u;
    mem1[t_off + kTitleOffSubState]        = 2u;
    mem1[t_off + kTitleOffProgScanState]   = 1u;
    mem1[t_off + kTitleOffProgScanCursor]  = 0u;
    mem1[t_off + kTitleOffDifficultyReady] = 1u;
    write_be32(mem1, g_title_addr + kTitleOffIntroFrameCounter, 180u);
    write_be32(mem1, g_title_addr + kTitleOffTitleMenuPhase, 4u);

    // Populate Port 0 PAD masks
    write_be32(mem1, kPort0HeldAddr, 0x00001001u);
    write_be32(mem1, kPort0TrigAddr, 0x00000100u);
    write_be32(mem1, kPort0ReleaseAddr, 0x00000002u);
    write_be32(mem1, kPort0RepeatAddr, 0x00001000u);

    VjMcpStructInspector insp(VjMcpStructInspector::make_flat_mem1_reader(mem1));
    const auto rep = insp.inspect_all();

    VJ_EXPECT(rep.g_sys.valid);
    VJ_EXPECT(rep.g_sys.main_loop_frame_counter == 4200u);
    VJ_EXPECT(rep.g_sys.last_vi_retrace_count == 4205u);
    VJ_EXPECT(std::fabs(rep.g_sys.viewport_w - 640.0f) < 1e-4f);
    VJ_EXPECT(std::fabs(rep.g_sys.camera_fovy_deg - 45.5f) < 1e-4f);
    VJ_EXPECT(rep.g_sys.unlocked_v_rated);
    VJ_EXPECT(rep.g_sys.unlocked_ultra_v_rated);
    VJ_EXPECT(rep.g_sys.vfx_slow_active);
    VJ_EXPECT(!rep.g_sys.vfx_mach_active);
    VJ_EXPECT(rep.g_sys.vfx_zoom_active);

    VJ_EXPECT(rep.g_title_ctx.valid);
    VJ_EXPECT(rep.g_title_ctx.title_major_state == 3u);
    VJ_EXPECT(rep.g_title_ctx.title_sub_state == 2u);
    VJ_EXPECT(rep.g_title_ctx.difficulty_ready == 1u);
    VJ_EXPECT(rep.g_title_ctx.intro_frame_counter == 180u);
    VJ_EXPECT(rep.g_title_ctx.title_menu_phase == 4u);

    VJ_EXPECT(rep.port0_pad.valid);
    VJ_EXPECT(rep.port0_pad.held_mask == 0x00001001u);
    VJ_EXPECT(rep.port0_pad.trig_mask == 0x00000100u);

    const std::string json = insp.format_full_report_json(rep);
    VJ_EXPECT(json.find("\"main_loop_frame_counter\":4200") != std::string::npos);
    VJ_EXPECT(json.find("\"vfx_slow\":true") != std::string::npos);
    VJ_EXPECT(json.find("\"vfx_mach\":false") != std::string::npos);
    VJ_EXPECT(json.find("\"vfx_zoom\":true") != std::string::npos);
    VJ_EXPECT(json.find("\"unlocked_ultra_v_rated\":true") != std::string::npos);
    VJ_EXPECT(json.find("\"title_major_state\":3") != std::string::npos);
}

void test_null_pointer_and_invalid_address_guards() {
    using namespace vj::mcp;
    using namespace vj::mcp::struct_insp_anchors;

    std::vector<uint8_t> mem1(kMem1SizeBytes, uint8_t{0});
    VjMcpStructInspector insp(VjMcpStructInspector::make_flat_mem1_reader(mem1));

    // Zeroed MEM1 -> null g_sys and g_title_ctx pointers handled cleanly
    const auto gs_null = insp.inspect_g_sys();
    const auto gt_null = insp.inspect_g_title_ctx();
    VJ_EXPECT(!gs_null.valid);
    VJ_EXPECT(gs_null.error.find("null") != std::string::npos);
    VJ_EXPECT(!gt_null.valid);
    VJ_EXPECT(gt_null.error.find("null") != std::string::npos);

    // Out-of-bounds pointer (above 24 MiB)
    write_be32(mem1, kGSysPtrAddr, kMem1CachedBase | 0x017FFFC0u); // insufficient span for 0x1B90
    const auto gs_oob = insp.inspect_g_sys();
    VJ_EXPECT(!gs_oob.valid);
    VJ_EXPECT(gs_oob.error.find("bounds") != std::string::npos);

    // Invalid low vector address
    VJ_EXPECT(!VjMcpStructInspector::is_valid_mem1_range(kMem1CachedBase | 0x00000100u, 4u));
    VJ_EXPECT(!VjMcpStructInspector::is_valid_mem1_range(0x12345678u, 4u));
}

} // namespace

int main() {
    test_full_struct_decoding_and_json();
    test_null_pointer_and_invalid_address_guards();

    std::cout << "test_mcp_struct_inspector: " << g_assertions
              << " assertions, " << g_failures << " failures.\n";
    return g_failures == 0 ? 0 : 1;
}
