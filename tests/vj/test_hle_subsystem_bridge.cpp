// ============================================================================
// Viewtiful Joe WinPort — Headless Unit Tests for VjHleSubsystemBridge
// ============================================================================

#include "runtime/vj_hle_subsystem_bridge.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <span>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

void check_impl(bool condition, const char* expr, int line) {
    if (!condition) {
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
        ++g_failures;
    }
}

#define VJ_CHECK(expr) check_impl((expr), #expr, __LINE__)

using vj::runtime::ArqDirection;
using vj::runtime::ArqPriority;
using vj::runtime::ArqRequestResult;
using vj::runtime::DvdReadResult;
using vj::runtime::DvdRequestState;
using vj::runtime::HleBridgeConfig;
using vj::runtime::HleBridgeSnapshot;
using vj::runtime::HleFrameStepResult;
using vj::runtime::LoadedRelRecord;
using vj::runtime::RelLifecycleResult;
using vj::runtime::RelocType;
using vj::runtime::SiPadInput;
using vj::runtime::ViMode;
using vj::runtime::VjHleSubsystemBridge;

void write_be16(std::vector<uint8_t>& buf, size_t off, uint16_t val) {
    buf[off + 0u] = static_cast<uint8_t>((val >> 8u) & 0xFFu);
    buf[off + 1u] = static_cast<uint8_t>(val & 0xFFu);
}

void write_be32(std::vector<uint8_t>& buf, size_t off, uint32_t val) {
    buf[off + 0u] = static_cast<uint8_t>((val >> 24u) & 0xFFu);
    buf[off + 1u] = static_cast<uint8_t>((val >> 16u) & 0xFFu);
    buf[off + 2u] = static_cast<uint8_t>((val >> 8u) & 0xFFu);
    buf[off + 3u] = static_cast<uint8_t>(val & 0xFFu);
}

// Synthesizes a clean-room minimal v3 GameCube .rel module with 1 executable code section
// (containing nop + blr) and 1 PpcAddr32 self-relocation pointing to section 1 offset 0.
std::vector<uint8_t> make_synthetic_rel_module(uint32_t module_id) {
    // Layout:
    // 0x00..0x4B: RelHeader v3 (76 bytes)
    // 0x4C..0x5B: Section table (2 entries * 8 bytes = 16 bytes: sec0 null, sec1 exec code)
    // 0x60..0x6B: Section 1 payload (12 bytes: 0x60000000, 0x4E800020, 0x00000000 patched by reloc)
    // 0x70..0x77: Import table (1 entry * 8 bytes = 8 bytes: self module_id -> reloc at 0x78)
    // 0x78..0x8F: Relocations (3 entries * 8 bytes = 24 bytes: DolphinSection(1), PpcAddr32(+8), DolphinEnd)
    std::vector<uint8_t> img(0x90u, uint8_t{0});

    write_be32(img, 0x00u, module_id); // id
    write_be32(img, 0x0Cu, 2u);        // num_sections
    write_be32(img, 0x10u, 0x4Cu);     // section_info_offset
    write_be32(img, 0x1Cu, 3u);        // version = 3
    write_be32(img, 0x20u, 0x20u);     // bss_size = 32 bytes
    write_be32(img, 0x24u, 0x78u);     // rel_offset
    write_be32(img, 0x28u, 0x70u);     // imp_offset
    write_be32(img, 0x2Cu, 8u);        // imp_size (1 import entry)
    img[0x30u] = 1u;                   // prolog_section = 1
    img[0x31u] = 1u;                   // epilog_section = 1
    img[0x32u] = 0u;                   // unresolved_section = 0
    img[0x33u] = 0u;                   // bss_section = 0
    write_be32(img, 0x34u, 0u);        // prolog_offset = 0
    write_be32(img, 0x38u, 4u);        // epilog_offset = 4
    write_be32(img, 0x3Cu, 0u);        // unresolved_offset = 0
    write_be32(img, 0x40u, 32u);       // align
    write_be32(img, 0x44u, 32u);       // bss_align
    write_be32(img, 0x48u, 0x78u);     // fix_size

    // Section 0: null
    write_be32(img, 0x4Cu, 0u);
    write_be32(img, 0x50u, 0u);
    // Section 1: offset 0x60 | exec bit (1), length 12 bytes
    write_be32(img, 0x54u, 0x60u | 1u);
    write_be32(img, 0x58u, 12u);

    // Section 1 payload
    write_be32(img, 0x60u, 0x60000000u); // nop
    write_be32(img, 0x64u, 0x4E800020u); // blr
    write_be32(img, 0x68u, 0x00000000u); // relocation target slot

    // Import entry 0: self module_id, reloc_offset = 0x78
    write_be32(img, 0x70u, module_id);
    write_be32(img, 0x74u, 0x78u);

    // Relocation 0: DolphinSection (section = 1)
    write_be16(img, 0x78u, 0u);
    img[0x7Au] = static_cast<uint8_t>(RelocType::DolphinSection);
    img[0x7Bu] = 1u;
    write_be32(img, 0x7Cu, 0u);

    // Relocation 1: PpcAddr32 at offset +8 -> section 1 + 0
    write_be16(img, 0x80u, 8u);
    img[0x82u] = static_cast<uint8_t>(RelocType::PpcAddr32);
    img[0x83u] = 1u;
    write_be32(img, 0x84u, 0u);

    // Relocation 2: DolphinEnd
    write_be16(img, 0x88u, 0u);
    img[0x8Au] = static_cast<uint8_t>(RelocType::DolphinEnd);
    img[0x8Bu] = 0u;
    write_be32(img, 0x8Cu, 0u);

    return img;
}

void test_deterministic_frame_step_vi_si_exi_gx() {
    HleBridgeConfig cfg{};
    cfg.vi_config.mode = ViMode::Ntsc60Progressive;
    cfg.initial_rtc_seconds = 1000u;
    cfg.auto_connect_port0 = true;
    VjHleSubsystemBridge bridge(cfg);

    SiPadInput pad{};
    pad.buttons = 0x0100u;
    pad.stick_x = 160u;
    pad.stick_y = 128u;
    VJ_CHECK(bridge.si().set_port_input(0u, pad));

    bridge.gx().write_bp_reg(0x00u, 0x00000001u);

    uint32_t retraces_sum = 0u;
    uint32_t polls_sum = 0u;
    for (uint32_t f = 0u; f < 60u; ++f) {
        const HleFrameStepResult step = bridge.step_frame();
        VJ_CHECK(step.frame_index == static_cast<uint64_t>(f + 1u));
        VJ_CHECK(step.vi_retraces >= 1u);
        retraces_sum += step.vi_retraces;
        polls_sum += step.si_polls_executed;
    }

    VJ_CHECK(retraces_sum == 60u);
    VJ_CHECK(polls_sum >= 60u);

    const HleBridgeSnapshot snap = bridge.snapshot();
    VJ_CHECK(snap.frames_stepped == 60ull);
    VJ_CHECK(snap.total_vi_retraces == 60ull);
    // 60 frames * 16683 us = 1,000,980 us -> RTC increments by 1 second
    VJ_CHECK(snap.exi_rtc_seconds == 1001u);
    VJ_CHECK(snap.vi.retrace_count == 60u);
}

void test_async_dvd_vfs_and_aram_dma_ticking() {
    HleBridgeConfig cfg{};
    cfg.dvd_cycles_per_frame = 50000ull;
    cfg.aram_chunks_per_frame = 4u;
    cfg.aram_chunk_size_bytes = 64u;
    VjHleSubsystemBridge bridge(cfg);

    // 1. Setup synthetic DVD override and enqueue async read
    const std::vector<uint8_t> expected_dvd = {0x56u, 0x4Au, 0x30u, 0x32u, 0xAAu, 0xBBu, 0xCCu, 0xDDu};
    VJ_CHECK(bridge.dvd_vfs().add_memory_override("/stage/test_asset.bin", expected_dvd, 10));

    bool dvd_cb_fired = false;
    DvdReadResult captured_dvd{};
    const uint64_t dvd_req_id = bridge.dvd_vfs().enqueue_read_path(
        "/stage/test_asset.bin",
        0u,
        static_cast<uint32_t>(expected_dvd.size()),
        1,
        [&](const DvdReadResult& res) {
            dvd_cb_fired = true;
            captured_dvd = res;
        }
    );
    VJ_CHECK(dvd_req_id != 0ull);

    // 2. Setup synthetic MRAM window and enqueue high + low priority ARAM DMA
    std::vector<uint8_t> mram(512u, uint8_t{0});
    for (size_t i = 0u; i < mram.size(); ++i) {
        mram[i] = static_cast<uint8_t>((i * 7u + 3u) & 0xFFu);
    }

    bridge.aram().set_mram_callbacks(
        [&mram](uint32_t addr, std::span<uint8_t> dst) -> bool {
            if (static_cast<size_t>(addr) + dst.size() > mram.size()) {
                return false;
            }
            std::copy_n(mram.data() + addr, dst.size(), dst.data());
            return true;
        },
        [&mram](uint32_t addr, std::span<const uint8_t> src) -> bool {
            if (static_cast<size_t>(addr) + src.size() > mram.size()) {
                return false;
            }
            std::copy_n(src.data(), src.size(), mram.data() + addr);
            return true;
        }
    );

    const uint32_t aram_hi_addr = bridge.aram().ar_alloc(128u);
    const uint32_t aram_lo_addr = bridge.aram().ar_alloc(128u);
    VJ_CHECK(aram_hi_addr != 0u);
    VJ_CHECK(aram_lo_addr != 0u);

    std::vector<uint32_t> completion_order;
    const uint64_t lo_id = bridge.aram().arq_post_request(
        1u,
        ArqDirection::MramToAram,
        ArqPriority::Low,
        128u,
        aram_lo_addr,
        128u,
        [&](const ArqRequestResult& r) {
            if (r.succeeded) {
                completion_order.push_back(r.owner);
            }
        }
    );
    const uint64_t hi_id = bridge.aram().arq_post_request(
        2u,
        ArqDirection::MramToAram,
        ArqPriority::High,
        0u,
        aram_hi_addr,
        128u,
        [&](const ArqRequestResult& r) {
            if (r.succeeded) {
                completion_order.push_back(r.owner);
            }
        }
    );
    VJ_CHECK(lo_id != 0ull && hi_id != 0ull);

    // One frame step processes 4 ARAM chunks (4 * 64B = 256B -> both requests complete) + DVD read
    const HleFrameStepResult step = bridge.step_frame();
    VJ_CHECK(step.dvd_requests_completed == 1u);
    VJ_CHECK(step.aram_chunks_processed == 4u);
    VJ_CHECK(dvd_cb_fired);
    VJ_CHECK(captured_dvd.state == DvdRequestState::Completed);
    VJ_CHECK(captured_dvd.data == expected_dvd);

    VJ_CHECK(completion_order.size() == 2u);
    VJ_CHECK(completion_order[0] == 2u); // High priority finished before Low
    VJ_CHECK(completion_order[1] == 1u);

    std::array<uint8_t, 128> verify_buf{};
    const size_t read_bytes = bridge.aram().read_aram(aram_hi_addr, verify_buf);
    VJ_CHECK(read_bytes == 128u);
    VJ_CHECK(std::equal(verify_buf.begin(), verify_buf.end(), mram.begin()));
}

void test_rel_module_lifecycle() {
    HleBridgeConfig cfg{};
    cfg.rel_region_base_vaddr = 0x02000000u;
    cfg.rel_region_size_bytes = 64u * 1024u;
    VjHleSubsystemBridge bridge(cfg);

    const std::vector<uint8_t> rel_bytes = make_synthetic_rel_module(42u);
    const RelLifecycleResult load_res = bridge.load_and_link_rel(rel_bytes);
    VJ_CHECK(load_res.ok);
    VJ_CHECK(load_res.record.module_id == 42u);
    VJ_CHECK(load_res.record.linked);
    VJ_CHECK(load_res.record.prolog_vaddr != 0u);
    VJ_CHECK(load_res.record.relocations_applied >= 1u);

    const LoadedRelRecord* found = bridge.find_loaded_rel(42u);
    VJ_CHECK(found != nullptr);
    VJ_CHECK(found->module_id == 42u);
    VJ_CHECK(bridge.list_loaded_rels().size() == 1u);

    // Verify PpcAddr32 patched slot at prolog_vaddr + 8 equals prolog_vaddr
    uint32_t patched_word = 0u;
    VJ_CHECK(bridge.rel_memory().read_be32(found->prolog_vaddr + 8u, patched_word));
    VJ_CHECK(patched_word == found->prolog_vaddr);

    VJ_CHECK(bridge.unlink_rel(42u));
    VJ_CHECK(bridge.find_loaded_rel(42u) == nullptr);
    VJ_CHECK(bridge.list_loaded_rels().empty());
    VJ_CHECK(!bridge.unlink_rel(42u));
}

void test_subframe_step_and_flush_pending_io() {
    VjHleSubsystemBridge bridge{};
    const std::vector<uint8_t> payload(16u, uint8_t{0x5Au});
    VJ_CHECK(bridge.dvd_vfs().add_memory_override("/ui/font.bin", payload, 5));

    bool completed = false;
    (void)bridge.dvd_vfs().enqueue_read_path(
        "/ui/font.bin",
        0u,
        16u,
        0,
        [&](const DvdReadResult& r) { completed = (r.state == DvdRequestState::Completed); }
    );

    // Sub-frame step with 0 DVD budget leaves request queued
    const HleFrameStepResult sub = bridge.step_microseconds(4000.0, 0ull, 0u);
    VJ_CHECK(sub.dvd_requests_completed == 0u);
    VJ_CHECK(bridge.dvd_vfs().pending_request_count() == 1u);

    // Flush drains the pending DVD request
    const uint32_t flushed = bridge.flush_pending_io();
    VJ_CHECK(flushed >= 1u);
    VJ_CHECK(completed);
    VJ_CHECK(bridge.dvd_vfs().pending_request_count() == 0u);
}

void test_full_reset_clears_all_subsystems() {
    HleBridgeConfig cfg{};
    cfg.initial_rtc_seconds = 500u;
    VjHleSubsystemBridge bridge(cfg);

    (void)bridge.step_frame();
    (void)bridge.step_frame();
    (void)bridge.load_and_link_rel(make_synthetic_rel_module(7u));
    (void)bridge.aram().ar_alloc(256u);

    bridge.reset();

    const HleBridgeSnapshot snap = bridge.snapshot();
    VJ_CHECK(snap.frames_stepped == 0ull);
    VJ_CHECK(snap.total_vi_retraces == 0ull);
    VJ_CHECK(snap.total_si_polls == 0ull);
    VJ_CHECK(snap.total_dvd_completed == 0ull);
    VJ_CHECK(snap.total_aram_chunks == 0ull);
    VJ_CHECK(snap.loaded_rel_count == 0u);
    VJ_CHECK(snap.vi.retrace_count == 0u);
    VJ_CHECK(snap.exi_rtc_seconds == 500u);
    VJ_CHECK(snap.aram_alloc.allocated_bytes == 0u);
    VJ_CHECK(snap.dvd_pending_requests == 0u);
}

} // namespace

int main() {
    test_deterministic_frame_step_vi_si_exi_gx();
    test_async_dvd_vfs_and_aram_dma_ticking();
    test_rel_module_lifecycle();
    test_subframe_step_and_flush_pending_io();
    test_full_reset_clears_all_subsystems();

    if (g_failures != 0) {
        std::cerr << "test_hle_subsystem_bridge FAILED with " << g_failures << " failure(s).\n";
        return EXIT_FAILURE;
    }

    std::cout << "test_hle_subsystem_bridge PASSED (all 5 test suites).\n";
    return EXIT_SUCCESS;
}
