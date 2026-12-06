#include "decompiled/vj_lift_sdk_card_advanced.hpp"

#include <cstdint>
#include <iostream>
#include <vector>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check((expr), #expr, __LINE__)

} // namespace

int main() {
    using namespace vj::decompiled;
    using namespace vj::runtime;

    DecompDispatchRegistry registry(
        VjLiftSdkCardAdvanced::kTextStart,
        VjLiftSdkCardAdvanced::kTextEnd
    );

    // 1. Register all 29 verified CARD SDK entry points & handlers
    VJ_CHECK(VjLiftSdkCardAdvanced::register_known_entries(registry) == 29u);
    VJ_CHECK(VjLiftSdkCardAdvanced::register_all_handlers(registry, false) == 29u);

    // Non-entry mid-function address inside __CARDUnlock must be rejected
    const auto non_entry = registry.register_handler(
        VjLiftSdkCardAdvanced::kVaCARDUnlock + 12u,
        "BadMidCardUnlock",
        VjLiftSdkCardAdvanced::descriptors()[0u].handler,
        false
    );
    VJ_CHECK(non_entry == DispatchRegisterStatus::NonEntryHookRejected);

    VjLiftSdkCardAdvanced card{};
    int32_t rc = 0;

    // 2. Mount Slot A (59 blocks) & unlock via registry dispatch
    VJ_CHECK(card.mount_slot(0u, CardBrokerCapacity::Blocks59) == CardBrokerStatus::Ready);
    VJ_CHECK(card.free_block_count(0u) == 59u);
    VJ_CHECK(registry.dispatch(VjLiftSdkCardAdvanced::kVaCARDUnlock, &card, 0u, 0x00000004u, rc));
    VJ_CHECK(rc == 0 && card.slot_metrics(0u).unlocked);

    // bitrev & DummyLen pure helpers via dispatch
    VJ_CHECK(registry.dispatch(VjLiftSdkCardAdvanced::kVaCARDBitrev, &card, 0x80000001u, 0u, rc));
    VJ_CHECK(static_cast<uint32_t>(rc) == 0x80000001u);
    VJ_CHECK(registry.dispatch(VjLiftSdkCardAdvanced::kVaCARDBitrev, &card, 0x0000000Fu, 0u, rc));
    VJ_CHECK(static_cast<uint32_t>(rc) == 0xF0000000u);
    VJ_CHECK(registry.dispatch(VjLiftSdkCardAdvanced::kVaCARDDummyLen, &card, 0x12345678u, 0u, rc));
    VJ_CHECK(rc >= 8 && rc <= 127);

    // 3. FAT block allocation & deallocation via dispatch
    VJ_CHECK(registry.dispatch(VjLiftSdkCardAdvanced::kVaCARDAllocBlock, &card, 0u, 4u, rc));
    VJ_CHECK(rc >= static_cast<int32_t>(kCardBrokerSystemBlocks));
    const uint32_t allocated_start = static_cast<uint32_t>(rc);
    VJ_CHECK(card.free_block_count(0u) == 55u);

    VJ_CHECK(registry.dispatch(VjLiftSdkCardAdvanced::kVaCARDFreeBlock, &card, 0u, allocated_start, rc));
    VJ_CHECK(rc == 0 && card.free_block_count(0u) == 59u);

    // Over-allocation must return InsSpace (-9)
    VJ_CHECK(registry.dispatch(VjLiftSdkCardAdvanced::kVaCARDAllocBlock, &card, 0u, 100u, rc));
    VJ_CHECK(rc == static_cast<int32_t>(CardBrokerStatus::InsSpace));

    // 4. Create, write, read, stat, rename, and delete a Viewtiful Joe save file
    int32_t file_no = -1;
    VJ_CHECK(card.create_file(0u, "VJOE_SAVE01", 12000u, file_no) == CardBrokerStatus::Ready);
    VJ_CHECK(file_no == 0);
    VJ_CHECK(card.free_block_count(0u) == 57u); // ceil(12000 / 8192) = 2 blocks

    // Duplicate filename rejected
    int32_t dup_no = -1;
    VJ_CHECK(card.create_file(0u, "VJOE_SAVE01", 8192u, dup_no) == CardBrokerStatus::Exist);

    // Write & read payload
    const std::vector<uint8_t> payload{0x56u, 0x4Au, 0x30u, 0x31u, 0xAAu, 0x55u};
    VJ_CHECK(card.write_file_data(0u, file_no, 64u, payload) == CardBrokerStatus::Ready);
    std::vector<uint8_t> readback{};
    VJ_CHECK(card.read_file_data(0u, file_no, 64u, 6u, readback) == CardBrokerStatus::Ready);
    VJ_CHECK(readback == payload);

    // CARDGetStatus / CARDSetStatusAsync / UpdateIconOffsets
    CardAdvDirEntry stat{};
    VJ_CHECK(card.get_status(0u, file_no, stat) == CardBrokerStatus::Ready);
    VJ_CHECK(stat.block_count == 2u && stat.filename == "VJOE_SAVE01");
    stat.icon_addr = 128u;
    stat.banner_format = 2u; // RGB5A3
    stat.permissions = 0x04u;
    VJ_CHECK(card.set_status(0u, file_no, stat) == CardBrokerStatus::Ready);
    VJ_CHECK(registry.dispatch(VjLiftSdkCardAdvanced::kVaCARDUpdateIconOffsets, &card, 0u, 0u, rc));
    VJ_CHECK(rc == static_cast<int32_t>(128u + 96u * 32u * 2u));

    // Open / IsOpened / IsPublic via registry dispatch
    VJ_CHECK(registry.dispatch(VjLiftSdkCardAdvanced::kVaCARDIsOpened, &card, 0u, 0u, rc));
    VJ_CHECK(rc == 1);
    VJ_CHECK(registry.dispatch(VjLiftSdkCardAdvanced::kVaCARDIsPublic, &card, 0u, 0u, rc));
    VJ_CHECK(rc == 1);
    VJ_CHECK(card.close_file(0u, file_no) == CardBrokerStatus::Ready);
    VJ_CHECK(!card.is_file_opened(0u, file_no));
    VJ_CHECK(registry.dispatch(VjLiftSdkCardAdvanced::kVaCARDOpen, &card, 0u, 0u, rc));
    VJ_CHECK(rc == 0 && card.is_file_opened(0u, file_no));

    // Rename file & verify lookup
    VJ_CHECK(card.rename_file(0u, "VJOE_SAVE01", "VJOE_EP1_CLEAR") == CardBrokerStatus::Ready);
    VJ_CHECK(card.find_file_no(0u, "VJOE_SAVE01") == -1);
    VJ_CHECK(card.find_file_no(0u, "VJOE_EP1_CLEAR") == 0);

    // Delete via CARDDeleteAsync dispatch & verify FAT blocks reclaimed
    VJ_CHECK(registry.dispatch(VjLiftSdkCardAdvanced::kVaCARDDeleteAsync, &card, 0u, 0u, rc));
    VJ_CHECK(rc == 0);
    VJ_CHECK(card.free_block_count(0u) == 59u);
    VJ_CHECK(card.slot_metrics(0u).active_files == 0u);

    std::cout << "test_lift_sdk_card_advanced: "
              << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
