#include "vj_dvd_fst_vfs.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "FAIL at line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check((expr), #expr, __LINE__)

void push_be32(std::vector<uint8_t>& buf, uint32_t v) {
    buf.push_back(static_cast<uint8_t>((v >> 24u) & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 16u) & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
    buf.push_back(static_cast<uint8_t>(v & 0xFFu));
}

// Synthesizes a valid clean-room GameCube FST with:
// [0] / (dir, next=5)
// [1] /stage (dir, next=4)
// [2] /stage/Hero.bin (file, offset=0x100, size=16)
// [3] /stage/Boss.bin (file, offset=0x200, size=12)
// [4] /Readme.txt     (file, offset=0x300, size=8)
std::vector<uint8_t> build_synthetic_fst() {
    std::vector<uint8_t> str_table;
    auto add_str = [&](const std::string& s) -> uint32_t {
        const uint32_t off = static_cast<uint32_t>(str_table.size());
        str_table.insert(str_table.end(), s.begin(), s.end());
        str_table.push_back(0u);
        return off;
    };

    const uint32_t s_stage  = add_str("stage");
    const uint32_t s_hero   = add_str("Hero.bin");
    const uint32_t s_boss   = add_str("Boss.bin");
    const uint32_t s_readme = add_str("Readme.txt");

    std::vector<uint8_t> fst;
    auto push_entry = [&](uint8_t flag, uint32_t name_off, uint32_t f1, uint32_t f2) {
        push_be32(fst, (static_cast<uint32_t>(flag) << 24u) | (name_off & 0x00FFFFFFu));
        push_be32(fst, f1);
        push_be32(fst, f2);
    };

    push_entry(1u, 0u, 0u, 5u);            // 0: root
    push_entry(1u, s_stage, 0u, 4u);       // 1: /stage
    push_entry(0u, s_hero, 0x100u, 16u);   // 2: /stage/Hero.bin
    push_entry(0u, s_boss, 0x200u, 12u);   // 3: /stage/Boss.bin
    push_entry(0u, s_readme, 0x300u, 8u);  // 4: /Readme.txt

    fst.insert(fst.end(), str_table.begin(), str_table.end());
    return fst;
}

void test_fst_parse_and_case_insensitive_lookup() {
    using namespace vj::runtime;

    VjDvdFstVfs vfs;
    std::string err;
    const auto fst = build_synthetic_fst();
    VJ_CHECK(vfs.parse_fst(fst, err));
    VJ_CHECK(vfs.entry_count() == 5u);

    VJ_CHECK(vfs.path_to_entrynum("/stage/Hero.bin") == 2);
    VJ_CHECK(vfs.path_to_entrynum("STAGE\\hero.BIN") == 2);
    VJ_CHECK(vfs.path_to_entrynum("/STAGE/boss.bin") == 3);
    VJ_CHECK(vfs.path_to_entrynum("readme.txt") == 4);
    VJ_CHECK(vfs.path_to_entrynum("/missing/file.bin") == -1);

    const auto listed = vfs.list_paths("/stage");
    VJ_CHECK(listed.size() == 2u);

    // Malformed FST must fail cleanly
    std::vector<uint8_t> bad(4u, 0u);
    VJ_CHECK(!vfs.parse_fst(bad, err));
}

void test_mod_overlay_and_async_priority_queue() {
    using namespace vj::runtime;

    VjDvdFstVfs vfs;
    std::string err;
    VJ_CHECK(vfs.parse_fst(build_synthetic_fst(), err));

    // Synthetic backing disc image (1 KiB)
    std::vector<uint8_t> disc(0x400u, 0u);
    for (uint32_t i = 0u; i < 16u; ++i) { disc[0x100u + i] = static_cast<uint8_t>(0x10u + i); }
    for (uint32_t i = 0u; i < 12u; ++i) { disc[0x200u + i] = static_cast<uint8_t>(0x40u + i); }
    for (uint32_t i = 0u; i < 8u; ++i)  { disc[0x300u + i] = static_cast<uint8_t>('A' + i); }

    vfs.set_base_disc_reader([&](uint32_t off, uint32_t len, std::vector<uint8_t>& out) -> bool {
        if (static_cast<size_t>(off) + static_cast<size_t>(len) > disc.size()) {
            return false;
        }
        out.assign(disc.begin() + static_cast<std::ptrdiff_t>(off),
                   disc.begin() + static_cast<std::ptrdiff_t>(off + len));
        return true;
    });

    // Base read before mod override
    const auto base_hero = vfs.sync_read_path("/stage/hero.bin", 0u, 4u);
    VJ_CHECK(base_hero.state == DvdRequestState::Completed);
    VJ_CHECK(!base_hero.from_override);
    VJ_CHECK(base_hero.data.size() == 4u && base_hero.data[0] == 0x10u && base_hero.data[3] == 0x13u);

    // Mount temporary filesystem mod overlay for /stage/Hero.bin
    const auto tmp_dir = std::filesystem::current_path() / "build" / "w64_tmp_mod";
    std::filesystem::create_directories(tmp_dir / "stage");
    {
        std::ofstream ofs(tmp_dir / "stage" / "Hero.bin", std::ios::binary);
        const char patched[6] = { 'H', 'D', 'M', 'O', 'D', '!' };
        ofs.write(patched, 6);
    }
    VJ_CHECK(vfs.mount_mod_overlay(tmp_dir, 10, err));

    const auto res_hero = vfs.resolve_path("/STAGE/HERO.BIN");
    VJ_CHECK(res_hero.found && res_hero.is_overridden && res_hero.size_bytes == 6u);

    const auto mod_hero = vfs.sync_read(2, 0u, 6u);
    VJ_CHECK(mod_hero.state == DvdRequestState::Completed && mod_hero.from_override);
    VJ_CHECK(mod_hero.data.size() == 6u && mod_hero.data[0] == 'H' && mod_hero.data[5] == '!');

    // Priority layering: higher-priority memory override wins over priority 10 file override
    VJ_CHECK(vfs.add_memory_override("/stage/hero.bin", { 0xDEu, 0xADu, 0xBEu, 0xEFu }, 20));
    const auto mem_hero = vfs.sync_read(2, 0u, 4u);
    VJ_CHECK(mem_hero.from_override && mem_hero.data[0] == 0xDEu && mem_hero.data[3] == 0xEFu);

    // Removing override restores untouched base disc bytes (non-destructive)
    VJ_CHECK(vfs.remove_override("/stage/hero.bin"));
    const auto restored = vfs.sync_read(2, 0u, 4u);
    VJ_CHECK(!restored.from_override && restored.data[0] == 0x10u);

    // Async queue priority ordering + cancellation + cycle budget
    DvdTimingModel tm{};
    tm.seek_cycles        = 100u;
    tm.cycles_per_byte    = 10u;
    tm.override_seek_cost = 20u;
    vfs.set_timing_model(tm);

    std::vector<uint64_t> completion_order;
    bool canceled_seen = false;

    const uint64_t id_low = vfs.enqueue_read_path("/stage/boss.bin", 0u, 10u, 3, [&](const DvdReadResult& r) {
        if (r.state == DvdRequestState::Completed) { completion_order.push_back(r.request_id); }
    }); // cost = 100 + 100 = 200 cycles
    const uint64_t id_high = vfs.enqueue_read_path("/readme.txt", 0u, 8u, 0, [&](const DvdReadResult& r) {
        if (r.state == DvdRequestState::Completed) { completion_order.push_back(r.request_id); }
    }); // cost = 100 + 80 = 180 cycles
    const uint64_t id_cancel = vfs.enqueue_read_path("/stage/hero.bin", 0u, 8u, 1, [&](const DvdReadResult& r) {
        if (r.state == DvdRequestState::Canceled) { canceled_seen = true; }
    });

    VJ_CHECK(vfs.cancel_request(id_cancel));
    VJ_CHECK(canceled_seen);
    VJ_CHECK(vfs.pending_request_count() == 2u);

    // 100 cycles: not enough to finish high-priority request (180 cycles)
    VJ_CHECK(vfs.tick_cycles(100u) == 0u);
    // +100 cycles (200 total): finishes high-priority (180), leaves 20 cycles toward low-priority (200 -> 180)
    VJ_CHECK(vfs.tick_cycles(100u) == 1u);
    VJ_CHECK(completion_order.size() == 1u && completion_order[0] == id_high);
    // +180 cycles: finishes low-priority request
    VJ_CHECK(vfs.tick_cycles(180u) == 1u);
    VJ_CHECK(completion_order.size() == 2u && completion_order[1] == id_low);
    VJ_CHECK(vfs.pending_request_count() == 0u);
    VJ_CHECK(vfs.stats().canceled_reads == 1u);

    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);
}

} // namespace

int main() {
    test_fst_parse_and_case_insensitive_lookup();
    test_mod_overlay_and_async_priority_queue();

    std::cout << "test_dvd_fst_vfs: passed=" << g_passed
              << " failed=" << g_failed << "\n";
    return (g_failed == 0) ? 0 : 1;
}
