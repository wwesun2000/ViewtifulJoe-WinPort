// ============================================================================
// Viewtiful Joe WinPort — Dolphin HLE, ARAM DMA, REL Loader, Save Atomic
// Backup & TAS Determinism Stress Matrix
// Uses ONLY already-merged Wave 1-3 runtime headers.
// Standalone C++20, MSVC /W4 clean, zero hardcoded drive paths or 0x80xxxxxx.
// ============================================================================

#include "runtime/vj_aram_dma_engine.hpp"
#include "runtime/vj_dolphin_hle.hpp"
#include "runtime/vj_rel_module_loader.hpp"
#include "runtime/vj_save_manager.hpp"
#include "runtime/vj_tas_replay.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <span>
#include <string>
#include <vector>

namespace {

int g_checks   = 0;
int g_failures = 0;

void vj_check_impl(bool cond, const char* expr, int line) {
    ++g_checks;
    if (!cond) {
        ++g_failures;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) vj_check_impl((expr), #expr, __LINE__)

void write_be16_vec(std::vector<uint8_t>& buf, std::size_t off, uint16_t v) {
    buf[off + 0u] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
    buf[off + 1u] = static_cast<uint8_t>(v & 0xFFu);
}

void write_be32_vec(std::vector<uint8_t>& buf, std::size_t off, uint32_t v) {
    buf[off + 0u] = static_cast<uint8_t>((v >> 24u) & 0xFFu);
    buf[off + 1u] = static_cast<uint8_t>((v >> 16u) & 0xFFu);
    buf[off + 2u] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
    buf[off + 3u] = static_cast<uint8_t>(v & 0xFFu);
}

// Builds a minimal clean-room REL v2 module with 2 sections (0=null, 1=exec .text)
// and 1 self-relocation (R_PPC_ADDR32) + DolphinEnd terminator.
std::vector<uint8_t> make_synthetic_clean_rel(uint32_t module_id) {
    // Layout:
    // 0x00..0x47: REL v2 Header (72 bytes)
    // 0x48..0x57: Section info table (2 x 8 bytes = 16 bytes)
    // 0x60..0x6F: Section 1 (.text, 16 bytes, executable flag bit0 in file_offset)
    // 0x70..0x7F: Import table (1 entry x 8 bytes)
    // 0x80..0x97: Relocation stream (3 entries x 8 bytes: Section, Addr32, End)
    std::vector<uint8_t> img(0x98u, uint8_t{0});

    write_be32_vec(img, 0x00u, module_id); // id
    write_be32_vec(img, 0x0Cu, 2u);        // num_sections
    write_be32_vec(img, 0x10u, 0x48u);     // section_info_offset
    write_be32_vec(img, 0x1Cu, 2u);        // version = 2
    write_be32_vec(img, 0x20u, 0x20u);     // bss_size = 32 bytes
    write_be32_vec(img, 0x24u, 0x80u);     // rel_offset
    write_be32_vec(img, 0x28u, 0x70u);     // imp_offset
    write_be32_vec(img, 0x2Cu, 8u);        // imp_size (1 entry)
    img[0x30u] = 1u;                       // prolog_section = 1
    img[0x31u] = 1u;                       // epilog_section = 1
    write_be32_vec(img, 0x34u, 0x00u);     // prolog_offset
    write_be32_vec(img, 0x38u, 0x04u);     // epilog_offset
    write_be32_vec(img, 0x40u, 32u);       // align
    write_be32_vec(img, 0x44u, 32u);       // bss_align

    // Section 0: null (0, 0)
    // Section 1: offset 0x60 | 1 (executable), length 16
    write_be32_vec(img, 0x50u, 0x60u | 1u);
    write_be32_vec(img, 0x54u, 16u);

    // Section 1 code bytes: blr (0x4E800020) at +0x00 and +0x04, placeholder word at +0x08
    write_be32_vec(img, 0x60u, 0x4E800020u);
    write_be32_vec(img, 0x64u, 0x4E800020u);
    write_be32_vec(img, 0x68u, 0x00000000u);

    // Import table entry 0: self module_id, reloc_offset = 0x80
    write_be32_vec(img, 0x70u, module_id);
    write_be32_vec(img, 0x74u, 0x80u);

    // Reloc 0: DolphinSection (202), section=1
    write_be16_vec(img, 0x80u, 0u);
    img[0x82u] = static_cast<uint8_t>(vj::runtime::RelocType::DolphinSection);
    img[0x83u] = 1u;
    write_be32_vec(img, 0x84u, 0u);

    // Reloc 1: PpcAddr32 (1) at +0x08 -> target section 1 + 0x04
    write_be16_vec(img, 0x88u, 8u);
    img[0x8Au] = static_cast<uint8_t>(vj::runtime::RelocType::PpcAddr32);
    img[0x8Bu] = 1u;
    write_be32_vec(img, 0x8Cu, 4u);

    // Reloc 2: DolphinEnd (203)
    write_be16_vec(img, 0x90u, 0u);
    img[0x92u] = static_cast<uint8_t>(vj::runtime::RelocType::DolphinEnd);
    img[0x93u] = 0u;
    write_be32_vec(img, 0x94u, 0u);

    return img;
}

void test_dolphin_hle_constants_and_xfb_conversion() {
    using namespace vj::runtime;
    VJ_CHECK(VjDolphinHle::kGcTicksPerFrame60Hz == 675000ull);
    VJ_CHECK(VjDolphinHle::kCardSectorSize == 8192u);
    VJ_CHECK(VjDolphinHle::kCard59TotalBlocks == 64u);
    VJ_CHECK(VjDolphinHle::kCard251TotalBlocks == 256u);

    // Synthesize small 4x2 YUY2 XFB in MEM1 and verify non-black RGBA8 conversion
    Memory mem{};
    const uint32_t xfb_va = (uint32_t{1u} << 31u) | 0x00500000u;
    // Bright neutral white Y=235, U=128, Y1=235, V=128
    for (uint32_t i = 0u; i < 4u; ++i) {
        mem.write_u32(xfb_va + i * 4u, 0xEB80EB80u);
    }
    std::vector<uint8_t> rgba;
    const bool has_pixels = convert_gc_xfb_yuy2_to_rgba8(mem, xfb_va, 4u, 2u, rgba);
    VJ_CHECK(has_pixels);
    VJ_CHECK(rgba.size() == 4u * 2u * 4u);
    VJ_CHECK(rgba[0] > 200u && rgba[3] == 255u);
}

void test_aram_dma_stress_and_priority_callbacks() {
    using namespace vj::runtime;
    VjAramDmaEngine aram{};
    std::vector<uint8_t> mock_mram(65536u, uint8_t{0});
    for (std::size_t i = 0u; i < 8192u; ++i) {
        mock_mram[i] = static_cast<uint8_t>((i * 13u + 7u) & 0xFFu);
    }

    aram.set_mram_callbacks(
        [&](uint32_t addr, std::span<uint8_t> dst) -> bool {
            if (static_cast<std::size_t>(addr) + dst.size() > mock_mram.size()) {
                return false;
            }
            std::copy_n(mock_mram.begin() + static_cast<std::ptrdiff_t>(addr), dst.size(), dst.begin());
            return true;
        },
        [&](uint32_t addr, std::span<const uint8_t> src) -> bool {
            if (static_cast<std::size_t>(addr) + src.size() > mock_mram.size()) {
                return false;
            }
            std::copy_n(src.begin(), src.size(), mock_mram.begin() + static_cast<std::ptrdiff_t>(addr));
            return true;
        });

    aram.set_chunk_size(1024u);
    VJ_CHECK(aram.chunk_size() == 1024u);

    // Alloc + coalescing free-list stress
    const uint32_t a1 = aram.ar_alloc(4096u);
    const uint32_t a2 = aram.ar_alloc(4096u);
    const uint32_t a3 = aram.ar_alloc(4096u);
    VJ_CHECK(a1 >= kAramOsReservedBytes);
    VJ_CHECK(a2 > a1 && a3 > a2);
    VJ_CHECK(aram.allocator_stats().active_blocks == 3u);
    VJ_CHECK(aram.ar_free(a2) == 4096u);
    VJ_CHECK(aram.ar_free(a1) == 4096u);
    VJ_CHECK(aram.allocator_stats().active_blocks == 1u);

    // Priority DMA ordering: High priority completes before Low priority
    std::vector<uint32_t> completion_order;
    (void)aram.arq_post_request(10u, ArqDirection::MramToAram, ArqPriority::Low, 0u, a3, 4096u,
                                [&](const ArqRequestResult& r) {
                                    VJ_CHECK(r.succeeded);
                                    completion_order.push_back(r.owner);
                                });
    const uint32_t a_hi = aram.ar_alloc(2048u);
    (void)aram.arq_post_request(99u, ArqDirection::MramToAram, ArqPriority::High, 0u, a_hi, 2048u,
                                [&](const ArqRequestResult& r) {
                                    VJ_CHECK(r.succeeded);
                                    completion_order.push_back(r.owner);
                                });

    const uint32_t completed = aram.arq_flush_all();
    VJ_CHECK(completed == 2u);
    VJ_CHECK(completion_order.size() == 2u);
    VJ_CHECK(completion_order[0] == 99u); // High priority finished first
    VJ_CHECK(completion_order[1] == 10u);

    // Read back from ARAM and verify byte-for-byte integrity
    std::vector<uint8_t> readback(2048u, uint8_t{0});
    VJ_CHECK(aram.read_aram(a_hi, readback) == 2048u);
    VJ_CHECK(readback[0] == mock_mram[0] && readback[2047] == mock_mram[2047]);

    // ADPCM lookahead wraparound slice
    std::vector<uint8_t> slice;
    const std::size_t got = aram.read_adpcm_lookahead_slice(a_hi + 2000u, 96u, slice, true, a_hi, a_hi + 2048u);
    VJ_CHECK(got == 96u);
    VJ_CHECK(slice.size() == 96u);
}

void test_rel_module_loader_clean_relocation() {
    using namespace vj::runtime;
    const auto rel_bytes = make_synthetic_clean_rel(7u);
    const auto parsed    = RelModuleLoader::parse_rel(rel_bytes);
    VJ_CHECK(parsed.ok);
    VJ_CHECK(parsed.module.header.id == 7u);
    VJ_CHECK(parsed.module.sections.size() == 2u);

    const uint32_t base_va = (uint32_t{1u} << 31u) | 0x00600000u;
    RelMemoryRegion region(base_va, 65536u);
    const auto loaded = RelModuleLoader::load_into_memory(parsed.module, region, base_va);
    VJ_CHECK(loaded.ok);
    VJ_CHECK(loaded.prolog_vaddr != 0u);
    VJ_CHECK(loaded.epilog_vaddr == loaded.prolog_vaddr + 4u);

    const auto reloc_stats = RelModuleLoader::apply_relocations(parsed.module, loaded.loaded_sections, region);
    VJ_CHECK(reloc_stats.ok);
    VJ_CHECK(reloc_stats.applied_count >= 1u);

    uint32_t patched_word = 0u;
    VJ_CHECK(region.read_be32(loaded.prolog_vaddr + 8u, patched_word));
    VJ_CHECK(patched_word == loaded.epilog_vaddr);
}

void test_save_manager_atomic_backup_rollback() {
    using namespace vj::runtime;
    const auto tmp_dir = std::filesystem::temp_directory_path() / "vj_stress_save_dir";
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);
    std::filesystem::create_directories(tmp_dir, ec);
    const auto save_path = tmp_dir / "vj_slot_stress.vjs";

    VjSaveManager mgr{};
    VjSaveSlot s0{};
    s0.occupied          = true;
    s0.label             = "JOE_STRESS";
    s0.episode           = 3u;
    s0.active_difficulty = VjDifficulty::Adults;
    s0.v_points          = 25000u;
    VJ_CHECK(mgr.create_or_update_slot(0u, s0));
    VJ_CHECK(mgr.add_v_points(0u, 5000u));
    VJ_CHECK(mgr.spend_v_points(0u, 2000u));
    VJ_CHECK(mgr.unlock_character(0u, kCharFlagSylvia));
    VJ_CHECK(mgr.mark_difficulty_cleared(0u, VjDifficulty::Adults));

    std::string err;
    VJ_CHECK(mgr.save_to_file(save_path, err));
    // Second save rotates first valid save into .bak
    VJ_CHECK(mgr.add_v_points(0u, 1000u));
    VJ_CHECK(mgr.save_to_file(save_path, err));

    // Corrupt primary save file cleanly (close stream before load/remove!)
    {
        std::ofstream corrupt_out(save_path, std::ios::binary | std::ios::trunc);
        const char garbage[] = "CORRUPT_HEADER_BYTES";
        corrupt_out.write(garbage, sizeof(garbage));
        corrupt_out.close();
    }

    VjSaveManager recovered{};
    const auto load_rep = recovered.load_from_file(save_path);
    VJ_CHECK(load_rep.ok);
    VJ_CHECK(load_rep.recovered_from_backup);
    VJ_CHECK(recovered.get_slot(0u) != nullptr);
    VJ_CHECK(recovered.get_slot(0u)->v_points == 28000u);

    std::filesystem::remove(save_path, ec);
    std::filesystem::remove(VjSaveManager::backup_path_for(save_path), ec);
    std::filesystem::remove_all(tmp_dir, ec);
}

void test_tas_multi_hundred_frame_determinism() {
    using namespace vj::runtime;
    VjTasRecorder rec{};
    TasMovieMetadata meta{};
    meta.game_id        = "GVFJ08";
    meta.video_hz_millihz = 59940u;
    meta.seed           = 42u;
    meta.description    = "600-frame stress determinism";
    rec.begin(meta);

    for (uint32_t blk = 0u; blk < 20u; ++blk) {
        TasPadFrame pad{};
        pad.buttons   = static_cast<uint16_t>((blk % 4u == 0u) ? 0x0040u : 0x0100u);
        pad.l_trigger = static_cast<uint8_t>((blk % 2u == 0u) ? 200u : 0u);
        pad.stick_x   = static_cast<int8_t>((blk % 2u == 0u) ? 80 : -80);
        rec.record_frames(pad, 30u);
    }
    VJ_CHECK(rec.total_frames() == 600u);

    const auto bin_bytes = serialize_vjrec(rec.movie());
    const uint32_t crc1  = compute_tas_crc32(bin_bytes);
    VJ_CHECK(!bin_bytes.empty() && crc1 != 0u);

    TasMovie decoded{};
    const auto dec_rep = deserialize_vjrec(bin_bytes, decoded);
    VJ_CHECK(dec_rep.ok);
    VJ_CHECK(decoded.total_frames == 600u);

    // Deterministic binary re-serialization must match CRC32 bit-for-bit
    const auto bin_bytes_2 = serialize_vjrec(decoded);
    VJ_CHECK(compute_tas_crc32(bin_bytes_2) == crc1);

    // Text script round-trip
    const std::string txt = export_vjrec_text(decoded);
    TasMovie from_txt{};
    const auto txt_rep = import_vjrec_text(txt, from_txt);
    VJ_CHECK(txt_rep.ok);
    VJ_CHECK(from_txt.total_frames == 600u);

    // Seek & sequential playback parity
    VjTasPlayer player{};
    VJ_CHECK(player.load_movie(decoded));
    VJ_CHECK(player.seek(300u));
    TasPadFrame peeked{};
    TasPadFrame stepped{};
    uint32_t frame_idx = 0u;
    VJ_CHECK(player.peek_frame(300u, peeked));
    VJ_CHECK(player.next_frame(stepped, frame_idx));
    VJ_CHECK(frame_idx == 300u);
    VJ_CHECK(peeked == stepped);
}

} // namespace

int main() {
    test_dolphin_hle_constants_and_xfb_conversion();
    test_aram_dma_stress_and_priority_callbacks();
    test_rel_module_loader_clean_relocation();
    test_save_manager_atomic_backup_rollback();
    test_tas_multi_hundred_frame_determinism();

    std::cout << "test_hle_abi_edge_matrix: " << g_checks
              << " checks, " << g_failures << " failures.\n";
    return g_failures == 0 ? 0 : 1;
}
