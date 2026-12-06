#include "decompiled/vj_lift_sdk_card_advanced.hpp"

#include <algorithm>
#include <cstring>

namespace vj::decompiled {

using vj::runtime::CardBrokerCapacity;
using vj::runtime::CardBrokerStatus;
using vj::runtime::kCardBrokerMaxDirFiles;
using vj::runtime::kCardBrokerSectorBytes;
using vj::runtime::kCardBrokerSlotCount;
using vj::runtime::kCardBrokerSystemBlocks;

VjLiftSdkCardAdvanced::VjLiftSdkCardAdvanced() {
    reset();
}

void VjLiftSdkCardAdvanced::reset() {
    for (auto& s : slots_) {
        s = CardSlot{};
    }
}

CardBrokerStatus VjLiftSdkCardAdvanced::mount_slot(uint8_t slot, CardBrokerCapacity cap) {
    if (slot >= kCardBrokerSlotCount) {
        return CardBrokerStatus::InvalidArg;
    }
    CardSlot& s = slots_[slot];
    s.mounted       = true;
    s.unlocked      = false;
    s.capacity      = cap;
    s.total_blocks  = static_cast<uint16_t>(cap);
    s.free_blocks   = s.total_blocks;
    s.fat.assign(static_cast<size_t>(s.total_blocks) + kCardBrokerSystemBlocks, kFatFreeEntry);
    s.dir.assign(kCardBrokerMaxDirFiles, CardAdvDirEntry{});
    s.fat_updates   = 0u;
    s.dir_updates   = 0u;
    s.bytes_read    = 0ull;
    s.bytes_written = 0ull;
    return CardBrokerStatus::Ready;
}

CardBrokerStatus VjLiftSdkCardAdvanced::unlock_slot(uint8_t slot, uint32_t card_id) {
    if (slot >= kCardBrokerSlotCount) {
        return CardBrokerStatus::InvalidArg;
    }
    CardSlot& s = slots_[slot];
    if (!s.mounted) {
        return CardBrokerStatus::NoCard;
    }
    s.card_id  = card_id;
    s.unlocked = true;
    return CardBrokerStatus::Ready;
}

int32_t VjLiftSdkCardAdvanced::alloc_blocks(
    uint8_t slot,
    uint16_t block_count,
    uint16_t& out_start_block
) {
    out_start_block = kFatEndOfChain;
    if (slot >= kCardBrokerSlotCount || block_count == 0u) {
        return static_cast<int32_t>(CardBrokerStatus::InvalidArg);
    }
    CardSlot& s = slots_[slot];
    if (!s.mounted) {
        return static_cast<int32_t>(CardBrokerStatus::NoCard);
    }
    if (block_count > s.free_blocks) {
        return static_cast<int32_t>(CardBrokerStatus::InsSpace);
    }

    std::vector<uint16_t> chosen;
    chosen.reserve(block_count);
    for (uint16_t blk = static_cast<uint16_t>(kCardBrokerSystemBlocks);
         blk < static_cast<uint16_t>(s.fat.size()) && chosen.size() < block_count;
         ++blk) {
        if (s.fat[blk] == kFatFreeEntry) {
            chosen.push_back(blk);
        }
    }
    if (chosen.size() < block_count) {
        return static_cast<int32_t>(CardBrokerStatus::InsSpace);
    }
    for (size_t i = 0u; i < chosen.size(); ++i) {
        s.fat[chosen[i]] = (i + 1u < chosen.size()) ? chosen[i + 1u] : kFatEndOfChain;
    }
    s.free_blocks = static_cast<uint16_t>(s.free_blocks - block_count);
    ++s.fat_updates;
    out_start_block = chosen.front();
    return static_cast<int32_t>(out_start_block);
}

CardBrokerStatus VjLiftSdkCardAdvanced::free_block_chain(uint8_t slot, uint16_t start_block) {
    if (slot >= kCardBrokerSlotCount) {
        return CardBrokerStatus::InvalidArg;
    }
    CardSlot& s = slots_[slot];
    if (!s.mounted) {
        return CardBrokerStatus::NoCard;
    }
    if (start_block < kCardBrokerSystemBlocks || start_block >= s.fat.size()) {
        return CardBrokerStatus::InvalidArg;
    }

    uint16_t cur = start_block;
    size_t guard = 0u;
    while (cur != kFatEndOfChain && cur != kFatFreeEntry && guard < s.fat.size()) {
        if (cur < kCardBrokerSystemBlocks || cur >= s.fat.size()) {
            return CardBrokerStatus::Broken;
        }
        const uint16_t next = s.fat[cur];
        s.fat[cur] = kFatFreeEntry;
        ++s.free_blocks;
        cur = next;
        ++guard;
    }
    ++s.fat_updates;
    return CardBrokerStatus::Ready;
}

uint16_t VjLiftSdkCardAdvanced::free_block_count(uint8_t slot) const noexcept {
    if (slot >= kCardBrokerSlotCount || !slots_[slot].mounted) {
        return 0u;
    }
    return slots_[slot].free_blocks;
}

uint32_t VjLiftSdkCardAdvanced::compute_icon_offset(const CardAdvDirEntry& e) noexcept {
    uint32_t off = e.icon_addr;
    if (e.banner_format == 1u) {
        off += 96u * 32u + 512u; // C8 banner + TLUT
    } else if (e.banner_format == 2u) {
        off += 96u * 32u * 2u;   // RGB5A3 banner
    }
    return off;
}

CardBrokerStatus VjLiftSdkCardAdvanced::create_file(
    uint8_t slot,
    std::string_view filename,
    uint32_t byte_length,
    int32_t& out_file_no,
    std::string_view game_id
) {
    out_file_no = -1;
    if (slot >= kCardBrokerSlotCount || filename.empty() || filename.size() > 32u || byte_length == 0u) {
        return CardBrokerStatus::InvalidArg;
    }
    CardSlot& s = slots_[slot];
    if (!s.mounted) {
        return CardBrokerStatus::NoCard;
    }
    if (find_file_no(slot, filename) >= 0) {
        return CardBrokerStatus::Exist;
    }

    int32_t free_idx = -1;
    for (size_t i = 0u; i < s.dir.size(); ++i) {
        if (!s.dir[i].in_use) {
            free_idx = static_cast<int32_t>(i);
            break;
        }
    }
    if (free_idx < 0) {
        return CardBrokerStatus::InsSpace;
    }

    const uint16_t blocks = static_cast<uint16_t>((byte_length + kCardBrokerSectorBytes - 1u) / kCardBrokerSectorBytes);
    uint16_t start_blk = kFatEndOfChain;
    const int32_t alloc_rc = alloc_blocks(slot, blocks, start_blk);
    if (alloc_rc < 0) {
        return static_cast<CardBrokerStatus>(alloc_rc);
    }

    CardAdvDirEntry& entry = s.dir[static_cast<size_t>(free_idx)];
    entry = CardAdvDirEntry{};
    entry.in_use      = true;
    entry.opened      = true;
    entry.is_public   = true;
    entry.game_id     = std::string(game_id);
    entry.filename    = std::string(filename);
    entry.start_block = start_blk;
    entry.block_count = blocks;
    entry.byte_length = blocks * kCardBrokerSectorBytes;
    entry.icon_offset = compute_icon_offset(entry);
    entry.data.assign(entry.byte_length, 0u);

    ++s.dir_updates;
    out_file_no = free_idx;
    return CardBrokerStatus::Ready;
}

CardBrokerStatus VjLiftSdkCardAdvanced::open_file(
    uint8_t slot,
    std::string_view filename,
    int32_t& out_file_no
) {
    out_file_no = find_file_no(slot, filename);
    if (out_file_no < 0) {
        return (slot >= kCardBrokerSlotCount) ? CardBrokerStatus::InvalidArg
             : (!slots_[slot].mounted ? CardBrokerStatus::NoCard : CardBrokerStatus::NoFile);
    }
    slots_[slot].dir[static_cast<size_t>(out_file_no)].opened = true;
    return CardBrokerStatus::Ready;
}

CardBrokerStatus VjLiftSdkCardAdvanced::close_file(uint8_t slot, int32_t file_no) {
    if (slot >= kCardBrokerSlotCount || file_no < 0 ||
        static_cast<size_t>(file_no) >= slots_[slot].dir.size()) {
        return CardBrokerStatus::InvalidArg;
    }
    if (!slots_[slot].dir[static_cast<size_t>(file_no)].in_use) {
        return CardBrokerStatus::NoFile;
    }
    slots_[slot].dir[static_cast<size_t>(file_no)].opened = false;
    return CardBrokerStatus::Ready;
}

bool VjLiftSdkCardAdvanced::is_file_opened(uint8_t slot, int32_t file_no) const noexcept {
    if (slot >= kCardBrokerSlotCount || !slots_[slot].mounted || file_no < 0 ||
        static_cast<size_t>(file_no) >= slots_[slot].dir.size()) {
        return false;
    }
    const auto& e = slots_[slot].dir[static_cast<size_t>(file_no)];
    return e.in_use && e.opened;
}

int32_t VjLiftSdkCardAdvanced::find_file_no(uint8_t slot, std::string_view filename) const noexcept {
    if (slot >= kCardBrokerSlotCount || !slots_[slot].mounted) {
        return -1;
    }
    const auto& dir = slots_[slot].dir;
    for (size_t i = 0u; i < dir.size(); ++i) {
        if (dir[i].in_use && compare_filename(dir[i].filename, filename)) {
            return static_cast<int32_t>(i);
        }
    }
    return -1;
}

CardBrokerStatus VjLiftSdkCardAdvanced::write_file_data(
    uint8_t slot,
    int32_t file_no,
    uint32_t offset,
    const std::vector<uint8_t>& src
) {
    if (!is_file_opened(slot, file_no)) {
        return CardBrokerStatus::NoFile;
    }
    auto& e = slots_[slot].dir[static_cast<size_t>(file_no)];
    if (static_cast<size_t>(offset) + src.size() > e.data.size()) {
        return CardBrokerStatus::InvalidArg;
    }
    if (!src.empty()) {
        std::memcpy(e.data.data() + offset, src.data(), src.size());
        slots_[slot].bytes_written += src.size();
    }
    return CardBrokerStatus::Ready;
}

CardBrokerStatus VjLiftSdkCardAdvanced::read_file_data(
    uint8_t slot,
    int32_t file_no,
    uint32_t offset,
    uint32_t length,
    std::vector<uint8_t>& out_dst
) {
    if (!is_file_opened(slot, file_no)) {
        return CardBrokerStatus::NoFile;
    }
    const auto& e = slots_[slot].dir[static_cast<size_t>(file_no)];
    if (static_cast<size_t>(offset) + static_cast<size_t>(length) > e.data.size()) {
        return CardBrokerStatus::InvalidArg;
    }
    out_dst.resize(length);
    if (length > 0u) {
        std::memcpy(out_dst.data(), e.data.data() + offset, length);
        slots_[slot].bytes_read += length;
    }
    return CardBrokerStatus::Ready;
}

CardBrokerStatus VjLiftSdkCardAdvanced::get_status(
    uint8_t slot,
    int32_t file_no,
    CardAdvDirEntry& out_stat
) const {
    if (slot >= kCardBrokerSlotCount || !slots_[slot].mounted) {
        return CardBrokerStatus::NoCard;
    }
    if (file_no < 0 || static_cast<size_t>(file_no) >= slots_[slot].dir.size() ||
        !slots_[slot].dir[static_cast<size_t>(file_no)].in_use) {
        return CardBrokerStatus::NoFile;
    }
    out_stat = slots_[slot].dir[static_cast<size_t>(file_no)];
    return CardBrokerStatus::Ready;
}

CardBrokerStatus VjLiftSdkCardAdvanced::set_status(
    uint8_t slot,
    int32_t file_no,
    const CardAdvDirEntry& new_stat
) {
    if (slot >= kCardBrokerSlotCount || !slots_[slot].mounted) {
        return CardBrokerStatus::NoCard;
    }
    if (file_no < 0 || static_cast<size_t>(file_no) >= slots_[slot].dir.size() ||
        !slots_[slot].dir[static_cast<size_t>(file_no)].in_use) {
        return CardBrokerStatus::NoFile;
    }
    auto& e = slots_[slot].dir[static_cast<size_t>(file_no)];
    e.icon_addr     = new_stat.icon_addr;
    e.comment_addr  = new_stat.comment_addr;
    e.banner_format = new_stat.banner_format;
    e.icon_format   = new_stat.icon_format;
    e.permissions   = new_stat.permissions;
    e.is_public     = (e.permissions & 0x04u) != 0u;
    e.icon_offset   = compute_icon_offset(e);
    ++slots_[slot].dir_updates;
    return CardBrokerStatus::Ready;
}

CardBrokerStatus VjLiftSdkCardAdvanced::rename_file(
    uint8_t slot,
    std::string_view old_name,
    std::string_view new_name
) {
    if (new_name.empty() || new_name.size() > 32u) {
        return CardBrokerStatus::InvalidArg;
    }
    const int32_t idx = find_file_no(slot, old_name);
    if (idx < 0) {
        return CardBrokerStatus::NoFile;
    }
    if (find_file_no(slot, new_name) >= 0) {
        return CardBrokerStatus::Exist;
    }
    slots_[slot].dir[static_cast<size_t>(idx)].filename = std::string(new_name);
    ++slots_[slot].dir_updates;
    return CardBrokerStatus::Ready;
}

CardBrokerStatus VjLiftSdkCardAdvanced::delete_file(uint8_t slot, std::string_view filename) {
    const int32_t idx = find_file_no(slot, filename);
    if (idx < 0) {
        return (slot >= kCardBrokerSlotCount) ? CardBrokerStatus::InvalidArg
             : (!slots_[slot].mounted ? CardBrokerStatus::NoCard : CardBrokerStatus::NoFile);
    }
    auto& e = slots_[slot].dir[static_cast<size_t>(idx)];
    const uint16_t start_blk = e.start_block;
    e = CardAdvDirEntry{};
    ++slots_[slot].dir_updates;
    return free_block_chain(slot, start_blk);
}

uint32_t VjLiftSdkCardAdvanced::bitrev32(uint32_t val) noexcept {
    uint32_t out = 0u;
    for (int i = 0; i < 32; ++i) {
        out = (out << 1u) | (val & 1u);
        val >>= 1u;
    }
    return out;
}

uint32_t VjLiftSdkCardAdvanced::dummy_unlock_len(uint32_t seed) noexcept {
    const uint32_t v = ((seed >> 16u) ^ (seed & 0xFFFFu)) & 0x7Fu;
    return (v < 8u) ? (v + 8u) : v;
}

bool VjLiftSdkCardAdvanced::compare_filename(std::string_view a, std::string_view b) noexcept {
    return a == b;
}

CardAdvSlotMetrics VjLiftSdkCardAdvanced::slot_metrics(uint8_t slot) const noexcept {
    CardAdvSlotMetrics m{};
    m.slot_index = slot;
    if (slot >= kCardBrokerSlotCount) {
        return m;
    }
    const auto& s = slots_[slot];
    m.mounted           = s.mounted;
    m.unlocked          = s.unlocked;
    m.total_user_blocks = s.total_blocks;
    m.free_blocks       = s.free_blocks;
    m.fat_updates       = s.fat_updates;
    m.dir_updates       = s.dir_updates;
    m.bytes_read        = s.bytes_read;
    m.bytes_written     = s.bytes_written;
    for (const auto& e : s.dir) {
        if (e.in_use) {
            ++m.active_files;
        }
    }
    return m;
}

VjLiftSdkCardAdvanced* VjLiftSdkCardAdvanced::as_self(void* user_ctx) noexcept {
    return static_cast<VjLiftSdkCardAdvanced*>(user_ctx);
}

int32_t VjLiftSdkCardAdvanced::thunk_get_fat_block(void* ctx, uint32_t a0, uint32_t) {
    auto* self = as_self(ctx);
    return self ? static_cast<int32_t>(self->free_block_count(static_cast<uint8_t>(a0))) : -1;
}

int32_t VjLiftSdkCardAdvanced::thunk_block_write_cb(void* ctx, uint32_t a0, uint32_t) {
    auto* self = as_self(ctx);
    if (!self || a0 >= kCardBrokerSlotCount) return -15;
    ++self->slots_[a0].fat_updates;
    return 0;
}

int32_t VjLiftSdkCardAdvanced::thunk_block_erase_cb(void* ctx, uint32_t a0, uint32_t) {
    auto* self = as_self(ctx);
    return (self && a0 < kCardBrokerSlotCount) ? 0 : -15;
}

int32_t VjLiftSdkCardAdvanced::thunk_alloc_block(void* ctx, uint32_t a0, uint32_t a1) {
    auto* self = as_self(ctx);
    if (!self) return -15;
    uint16_t start_blk = kFatEndOfChain;
    return self->alloc_blocks(static_cast<uint8_t>(a0), static_cast<uint16_t>(a1), start_blk);
}

int32_t VjLiftSdkCardAdvanced::thunk_free_block(void* ctx, uint32_t a0, uint32_t a1) {
    auto* self = as_self(ctx);
    if (!self) return -15;
    return static_cast<int32_t>(self->free_block_chain(static_cast<uint8_t>(a0), static_cast<uint16_t>(a1)));
}

int32_t VjLiftSdkCardAdvanced::thunk_update_fat(void* ctx, uint32_t a0, uint32_t) {
    auto* self = as_self(ctx);
    if (!self || a0 >= kCardBrokerSlotCount || !self->slots_[a0].mounted) return -3;
    ++self->slots_[a0].fat_updates;
    return 0;
}

int32_t VjLiftSdkCardAdvanced::thunk_delete_cb(void* ctx, uint32_t a0, uint32_t) {
    auto* self = as_self(ctx);
    return (self && a0 < kCardBrokerSlotCount) ? 0 : -15;
}

int32_t VjLiftSdkCardAdvanced::thunk_delete_async(void* ctx, uint32_t a0, uint32_t a1) {
    auto* self = as_self(ctx);
    if (!self || a0 >= kCardBrokerSlotCount || !self->slots_[a0].mounted) return -3;
    if (a1 >= self->slots_[a0].dir.size() || !self->slots_[a0].dir[a1].in_use) return -4;
    const std::string fname = self->slots_[a0].dir[a1].filename;
    return static_cast<int32_t>(self->delete_file(static_cast<uint8_t>(a0), fname));
}

int32_t VjLiftSdkCardAdvanced::thunk_get_dir_block(void* ctx, uint32_t a0, uint32_t) {
    auto* self = as_self(ctx);
    if (!self || a0 >= kCardBrokerSlotCount) return -15;
    return static_cast<int32_t>(self->slot_metrics(static_cast<uint8_t>(a0)).active_files);
}

int32_t VjLiftSdkCardAdvanced::thunk_dir_write_cb(void* ctx, uint32_t a0, uint32_t) {
    auto* self = as_self(ctx);
    if (!self || a0 >= kCardBrokerSlotCount) return -15;
    ++self->slots_[a0].dir_updates;
    return 0;
}

int32_t VjLiftSdkCardAdvanced::thunk_dir_erase_cb(void* ctx, uint32_t a0, uint32_t) {
    auto* self = as_self(ctx);
    return (self && a0 < kCardBrokerSlotCount) ? 0 : -15;
}

int32_t VjLiftSdkCardAdvanced::thunk_update_dir(void* ctx, uint32_t a0, uint32_t) {
    auto* self = as_self(ctx);
    if (!self || a0 >= kCardBrokerSlotCount || !self->slots_[a0].mounted) return -3;
    ++self->slots_[a0].dir_updates;
    return 0;
}

int32_t VjLiftSdkCardAdvanced::thunk_compare_filename(void*, uint32_t a0, uint32_t a1) {
    return (a0 == a1) ? 1 : 0;
}

int32_t VjLiftSdkCardAdvanced::thunk_card_access(void* ctx, uint32_t a0, uint32_t a1) {
    auto* self = as_self(ctx);
    if (!self || a0 >= kCardBrokerSlotCount || !self->slots_[a0].mounted) return -3;
    if (a1 >= self->slots_[a0].dir.size() || !self->slots_[a0].dir[a1].in_use) return -4;
    return 0;
}

int32_t VjLiftSdkCardAdvanced::thunk_card_is_public(void* ctx, uint32_t a0, uint32_t a1) {
    auto* self = as_self(ctx);
    if (!self || a0 >= kCardBrokerSlotCount || a1 >= self->slots_[a0].dir.size()) return 0;
    return self->slots_[a0].dir[a1].is_public ? 1 : 0;
}

int32_t VjLiftSdkCardAdvanced::thunk_card_get_file_no(void* ctx, uint32_t a0, uint32_t a1) {
    auto* self = as_self(ctx);
    if (!self || a0 >= kCardBrokerSlotCount || a1 >= self->slots_[a0].dir.size()) return -4;
    return self->slots_[a0].dir[a1].in_use ? static_cast<int32_t>(a1) : -4;
}

int32_t VjLiftSdkCardAdvanced::thunk_card_open(void* ctx, uint32_t a0, uint32_t a1) {
    auto* self = as_self(ctx);
    if (!self || a0 >= kCardBrokerSlotCount || a1 >= self->slots_[a0].dir.size()) return -4;
    if (!self->slots_[a0].dir[a1].in_use) return -4;
    self->slots_[a0].dir[a1].opened = true;
    return 0;
}

int32_t VjLiftSdkCardAdvanced::thunk_card_is_opened(void* ctx, uint32_t a0, uint32_t a1) {
    auto* self = as_self(ctx);
    if (!self) return 0;
    return self->is_file_opened(static_cast<uint8_t>(a0), static_cast<int32_t>(a1)) ? 1 : 0;
}

int32_t VjLiftSdkCardAdvanced::thunk_card_read(void* ctx, uint32_t a0, uint32_t a1) {
    auto* self = as_self(ctx);
    if (!self || a0 >= kCardBrokerSlotCount || !self->slots_[a0].mounted) return -3;
    self->slots_[a0].bytes_read += a1;
    return 0;
}

int32_t VjLiftSdkCardAdvanced::thunk_card_write(void* ctx, uint32_t a0, uint32_t a1) {
    auto* self = as_self(ctx);
    if (!self || a0 >= kCardBrokerSlotCount || !self->slots_[a0].mounted) return -3;
    self->slots_[a0].bytes_written += a1;
    return 0;
}

int32_t VjLiftSdkCardAdvanced::thunk_update_icon_offsets(void* ctx, uint32_t a0, uint32_t a1) {
    auto* self = as_self(ctx);
    if (!self || a0 >= kCardBrokerSlotCount || a1 >= self->slots_[a0].dir.size()) return -15;
    auto& e = self->slots_[a0].dir[a1];
    e.icon_offset = compute_icon_offset(e);
    return static_cast<int32_t>(e.icon_offset);
}

int32_t VjLiftSdkCardAdvanced::thunk_get_status(void* ctx, uint32_t a0, uint32_t a1) {
    auto* self = as_self(ctx);
    if (!self) return -15;
    CardAdvDirEntry st{};
    return static_cast<int32_t>(self->get_status(static_cast<uint8_t>(a0), static_cast<int32_t>(a1), st));
}

int32_t VjLiftSdkCardAdvanced::thunk_set_status_async(void* ctx, uint32_t a0, uint32_t a1) {
    auto* self = as_self(ctx);
    if (!self || a0 >= kCardBrokerSlotCount || a1 >= self->slots_[a0].dir.size()) return -15;
    if (!self->slots_[a0].dir[a1].in_use) return -4;
    ++self->slots_[a0].dir_updates;
    return 0;
}

int32_t VjLiftSdkCardAdvanced::thunk_bitrev(void*, uint32_t a0, uint32_t) {
    return static_cast<int32_t>(bitrev32(a0));
}

int32_t VjLiftSdkCardAdvanced::thunk_read_array_unlock(void* ctx, uint32_t a0, uint32_t a1) {
    auto* self = as_self(ctx);
    if (!self) return -15;
    return static_cast<int32_t>(self->unlock_slot(static_cast<uint8_t>(a0), a1));
}

int32_t VjLiftSdkCardAdvanced::thunk_dummy_len(void*, uint32_t a0, uint32_t) {
    return static_cast<int32_t>(dummy_unlock_len(a0));
}

int32_t VjLiftSdkCardAdvanced::thunk_card_unlock(void* ctx, uint32_t a0, uint32_t a1) {
    auto* self = as_self(ctx);
    if (!self) return -15;
    return static_cast<int32_t>(self->unlock_slot(static_cast<uint8_t>(a0), a1));
}

int32_t VjLiftSdkCardAdvanced::thunk_unlock_init_cb(void* ctx, uint32_t a0, uint32_t) {
    auto* self = as_self(ctx);
    return (self && a0 < kCardBrokerSlotCount) ? 0 : -15;
}

int32_t VjLiftSdkCardAdvanced::thunk_unlock_done_cb(void* ctx, uint32_t a0, uint32_t) {
    auto* self = as_self(ctx);
    if (!self || a0 >= kCardBrokerSlotCount || !self->slots_[a0].mounted) return -3;
    self->slots_[a0].unlocked = true;
    return 0;
}

const std::array<CardAdvSdkEntryDescriptor, VjLiftSdkCardAdvanced::kVerifiedEntryCount>&
VjLiftSdkCardAdvanced::descriptors() noexcept {
    static constexpr std::array<CardAdvSdkEntryDescriptor, kVerifiedEntryCount> kTable{{
        // CARDBlock.o (6)
        {kVaCARDGetFatBlock,       8u,    "CARDBlock.o",  "__CARDGetFatBlock",      &thunk_get_fat_block},
        {kVaCARDBlockWriteCb,      212u,  "CARDBlock.o",  "WriteCallback",          &thunk_block_write_cb},
        {kVaCARDBlockEraseCb,      200u,  "CARDBlock.o",  "EraseCallback",          &thunk_block_erase_cb},
        {kVaCARDAllocBlock,        280u,  "CARDBlock.o",  "__CARDAllocBlock",       &thunk_alloc_block},
        {kVaCARDFreeBlock,         156u,  "CARDBlock.o",  "__CARDFreeBlock",        &thunk_free_block},
        {kVaCARDUpdateFatBlock,    172u,  "CARDBlock.o",  "__CARDUpdateFatBlock",   &thunk_update_fat},
        // CARDDelete.o (2)
        {kVaCARDDeleteCallback,    164u,  "CARDDelete.o", "DeleteCallback",         &thunk_delete_cb},
        {kVaCARDDeleteAsync,       272u,  "CARDDelete.o", "CARDDeleteAsync",        &thunk_delete_async},
        // CARDDir.o (4)
        {kVaCARDGetDirBlock,       8u,    "CARDDir.o",    "__CARDGetDirBlock",      &thunk_get_dir_block},
        {kVaCARDDirWriteCb,        208u,  "CARDDir.o",    "WriteCallback",          &thunk_dir_write_cb},
        {kVaCARDDirEraseCb,        200u,  "CARDDir.o",    "EraseCallback",          &thunk_dir_erase_cb},
        {kVaCARDUpdateDir,         196u,  "CARDDir.o",    "__CARDUpdateDir",        &thunk_update_dir},
        // CARDOpen.o (6)
        {kVaCARDCompareFileName,   104u,  "CARDOpen.o",   "__CARDCompareFileName",  &thunk_compare_filename},
        {kVaCARDAccess,            152u,  "CARDOpen.o",   "__CARDAccess",           &thunk_card_access},
        {kVaCARDIsPublic,          48u,   "CARDOpen.o",   "__CARDIsPublic",         &thunk_card_is_public},
        {kVaCARDGetFileNo,         336u,  "CARDOpen.o",   "__CARDGetFileNo",        &thunk_card_get_file_no},
        {kVaCARDOpen,              376u,  "CARDOpen.o",   "CARDOpen",               &thunk_card_open},
        {kVaCARDIsOpened,          8u,    "CARDOpen.o",   "__CARDIsOpened",         &thunk_card_is_opened},
        // CARDRdwr.o (2)
        {kVaCARDRead,              100u,  "CARDRdwr.o",   "__CARDRead",             &thunk_card_read},
        {kVaCARDWrite,             100u,  "CARDRdwr.o",   "__CARDWrite",            &thunk_card_write},
        // CARDStat.o (3)
        {kVaCARDUpdateIconOffsets, 504u,  "CARDStat.o",   "UpdateIconOffsets",      &thunk_update_icon_offsets},
        {kVaCARDGetStatus,         300u,  "CARDStat.o",   "CARDGetStatus",          &thunk_get_status},
        {kVaCARDSetStatusAsync,    372u,  "CARDStat.o",   "CARDSetStatusAsync",     &thunk_set_status_async},
        // CARDUnlock.o (6)
        {kVaCARDBitrev,            364u,  "CARDUnlock.o", "bitrev",                 &thunk_bitrev},
        {kVaCARDReadArrayUnlock,   324u,  "CARDUnlock.o", "ReadArrayUnlock",        &thunk_read_array_unlock},
        {kVaCARDDummyLen,          196u,  "CARDUnlock.o", "DummyLen",               &thunk_dummy_len},
        {kVaCARDUnlock,            2904u, "CARDUnlock.o", "__CARDUnlock",           &thunk_card_unlock},
        {kVaCARDUnlockInitCb,      112u,  "CARDUnlock.o", "InitCallback",           &thunk_unlock_init_cb},
        {kVaCARDUnlockDoneCb,      804u,  "CARDUnlock.o", "DoneCallback",           &thunk_unlock_done_cb}
    }};
    return kTable;
}

size_t VjLiftSdkCardAdvanced::register_known_entries(DecompDispatchRegistry& registry) {
    size_t count = 0u;
    for (const auto& d : descriptors()) {
        if (registry.register_known_entry_point(d.ppc_va, d.symbol_name)) {
            ++count;
        }
    }
    return count;
}

size_t VjLiftSdkCardAdvanced::register_all_handlers(
    DecompDispatchRegistry& registry,
    bool allow_override
) {
    size_t registered = 0u;
    for (const auto& d : descriptors()) {
        if (registry.register_handler(d.ppc_va, d.symbol_name, d.handler, allow_override) ==
            DispatchRegisterStatus::Ok) {
            ++registered;
        }
    }
    return registered;
}

} // namespace vj::decompiled
