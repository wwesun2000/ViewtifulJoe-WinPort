#include "vj_card_memcard.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;

namespace vj::runtime {

namespace {

constexpr uint32_t kHeaderPrimaryOff = 0x0000u;
constexpr uint32_t kHeaderBackupOff  = 0x0200u;
constexpr uint32_t kHeaderSliceBytes = 0x0200u; // 512 bytes; checksums at +0x1FC & +0x1FE

constexpr uint32_t kDirUpdateCntOff  = 0x1FFAu;
constexpr uint32_t kDirSumOff        = 0x1FFCu;
constexpr uint32_t kDirInvSumOff     = 0x1FFEu;

constexpr uint32_t kFatSumOff        = 0x0000u;
constexpr uint32_t kFatInvSumOff     = 0x0002u;
constexpr uint32_t kFatUpdateCntOff  = 0x0004u;
constexpr uint32_t kFatFreeCntOff    = 0x0006u;
constexpr uint32_t kFatLastAllocOff  = 0x0008u;
constexpr uint32_t kFatTableOff      = 0x000Au;

constexpr uint32_t kProgressMagic    = 0x564A5356u; // "VJSV"
constexpr uint16_t kProgressVersion  = 1u;
constexpr size_t   kProgressSize     = 32u;

inline uint16_t rd_be16(const uint8_t* p) noexcept {
    return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8u) | static_cast<uint16_t>(p[1]));
}

inline uint32_t rd_be32(const uint8_t* p) noexcept {
    return (static_cast<uint32_t>(p[0]) << 24u) |
           (static_cast<uint32_t>(p[1]) << 16u) |
           (static_cast<uint32_t>(p[2]) << 8u)  |
           static_cast<uint32_t>(p[3]);
}

inline void wr_be16(uint8_t* p, uint16_t v) noexcept {
    p[0] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
    p[1] = static_cast<uint8_t>(v & 0xFFu);
}

inline void wr_be32(uint8_t* p, uint32_t v) noexcept {
    p[0] = static_cast<uint8_t>((v >> 24u) & 0xFFu);
    p[1] = static_cast<uint8_t>((v >> 16u) & 0xFFu);
    p[2] = static_cast<uint8_t>((v >> 8u)  & 0xFFu);
    p[3] = static_cast<uint8_t>(v & 0xFFu);
}

inline bool is_newer_u16(uint16_t a, uint16_t b) noexcept {
    return static_cast<int16_t>(a - b) > 0;
}

} // namespace

CardChecksumPair compute_gc_card_checksums(std::span<const uint8_t> data) noexcept {
    uint16_t sum     = 0u;
    uint16_t inv_sum = 0u;
    const size_t word_count = data.size() / 2u;
    for (size_t i = 0u; i < word_count; ++i) {
        const uint16_t w = rd_be16(&data[i * 2u]);
        sum     = static_cast<uint16_t>(sum + w);
        inv_sum = static_cast<uint16_t>(inv_sum + static_cast<uint16_t>(w ^ 0xFFFFu));
    }
    if (sum == 0xFFFFu) sum = 0u;
    if (inv_sum == 0xFFFFu) inv_sum = 0u;
    return CardChecksumPair{sum, inv_sum};
}

std::string resolve_card_save_path(
    std::string_view saves_root,
    std::string_view game_id,
    int32_t slot_chan) {
    std::string root = saves_root.empty() ? std::string("saves") : std::string(saves_root);
    while (!root.empty() && (root.back() == '/' || root.back() == '\\')) {
        root.pop_back();
    }
    std::string gid;
    for (char c : game_id) {
        if (std::isalnum(static_cast<unsigned char>(c))) {
            gid.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
        }
        if (gid.size() == 6u) break;
    }
    if (gid.size() != 6u) {
        gid = "GVFJ08";
    }
    const char* slot_name = (slot_chan == 1) ? "card_b.raw" : "card_a.raw";
    return root + "/" + gid + "/" + slot_name;
}

std::vector<uint8_t> serialize_vj_progress_record(const VjProgressRecord& rec) {
    std::vector<uint8_t> out(kProgressSize, 0u);
    wr_be32(&out[0x00u], kProgressMagic);
    wr_be16(&out[0x04u], kProgressVersion);
    for (size_t i = 0u; i < 6u; ++i) {
        out[0x06u + i] = (i < rec.game_id.size()) ? static_cast<uint8_t>(rec.game_id[i]) : static_cast<uint8_t>(' ');
    }
    out[0x0Cu] = static_cast<uint8_t>(rec.difficulty);
    out[0x0Du] = rec.cleared_stage;
    out[0x0Eu] = rec.lives;
    out[0x0Fu] = rec.vfx_gauge_max;
    wr_be32(&out[0x10u], rec.v_points);
    wr_be32(&out[0x14u], rec.unlock_flags);
    wr_be32(&out[0x18u], rec.play_time_sec);
    const auto csum = compute_gc_card_checksums(std::span<const uint8_t>(out.data(), 0x1Cu));
    wr_be16(&out[0x1Cu], csum.sum);
    wr_be16(&out[0x1Eu], csum.inv_sum);
    return out;
}

std::optional<VjProgressRecord> deserialize_vj_progress_record(std::span<const uint8_t> bytes) {
    if (bytes.size() < kProgressSize) {
        return std::nullopt;
    }
    if (rd_be32(&bytes[0x00u]) != kProgressMagic || rd_be16(&bytes[0x04u]) != kProgressVersion) {
        return std::nullopt;
    }
    const auto expected = compute_gc_card_checksums(bytes.subspan(0u, 0x1Cu));
    if (rd_be16(&bytes[0x1Cu]) != expected.sum || rd_be16(&bytes[0x1Eu]) != expected.inv_sum) {
        return std::nullopt;
    }
    const uint8_t diff_raw = bytes[0x0Cu];
    const uint8_t stage    = bytes[0x0Du];
    if (diff_raw > static_cast<uint8_t>(VjDifficulty::UltraVRated) || stage > 7u) {
        return std::nullopt;
    }
    VjProgressRecord rec{};
    rec.game_id.assign(reinterpret_cast<const char*>(&bytes[0x06u]), 6u);
    rec.difficulty    = static_cast<VjDifficulty>(diff_raw);
    rec.cleared_stage = stage;
    rec.lives         = bytes[0x0Eu];
    rec.vfx_gauge_max = bytes[0x0Fu];
    rec.v_points      = rd_be32(&bytes[0x10u]);
    rec.unlock_flags  = rd_be32(&bytes[0x14u]);
    rec.play_time_sec = rd_be32(&bytes[0x18u]);
    return rec;
}

std::string VjCardMemCard::normalize_game_id(std::string_view gid) {
    std::string out;
    out.reserve(6u);
    for (char c : gid) {
        if (std::isalnum(static_cast<unsigned char>(c))) {
            out.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
        }
        if (out.size() == 6u) break;
    }
    while (out.size() < 6u) {
        out.push_back('0');
    }
    return out;
}

bool VjCardMemCard::set_active_game_id(const std::string& game_id) {
    if (game_id.size() < 4u) return false;
    active_game_id_ = normalize_game_id(game_id);
    return true;
}

CardResult VjCardMemCard::probe_ex(int32_t& out_mem_size_mbits, int32_t& out_sector_size) const noexcept {
    if (!mounted_) {
        return CardResult::NoCard;
    }
    out_mem_size_mbits = (total_blocks_ >= kCard251TotalBlocks) ? 16 : 4;
    out_sector_size    = static_cast<int32_t>(kSectorSize);
    return CardResult::Ready;
}

bool VjCardMemCard::verify_header_slice(size_t base_off) const noexcept {
    if (base_off + kHeaderSliceBytes > raw_image_.size()) {
        return false;
    }
    const uint8_t* hdr = &raw_image_[base_off];
    if (std::memcmp(hdr, "VJCARD01", 8u) != 0) {
        return false;
    }
    const uint16_t size_mbits = rd_be16(&hdr[0x22u]);
    if (size_mbits != 4u && size_mbits != 16u) {
        return false;
    }
    const auto csum = compute_gc_card_checksums(std::span<const uint8_t>(hdr, kHeaderSliceBytes - 4u));
    return rd_be16(&hdr[0x1FCu]) == csum.sum && rd_be16(&hdr[0x1FEu]) == csum.inv_sum;
}

void VjCardMemCard::write_header_block() {
    std::memset(raw_image_.data(), 0xFF, kSectorSize);
    std::array<uint8_t, kHeaderSliceBytes> hdr{};
    std::memcpy(&hdr[0x00u], "VJCARD01", 8u);
    wr_be32(&hdr[0x08u], 0x47434D43u); // "GCMC" format tag
    wr_be32(&hdr[0x0Cu], logical_clock_);
    wr_be16(&hdr[0x22u], (total_blocks_ >= kCard251TotalBlocks) ? 16u : 4u);
    wr_be16(&hdr[0x24u], 0u); // Encoding: 0 = ASCII / Shift-JIS
    const auto csum = compute_gc_card_checksums(std::span<const uint8_t>(hdr.data(), kHeaderSliceBytes - 4u));
    wr_be16(&hdr[0x1FCu], csum.sum);
    wr_be16(&hdr[0x1FEu], csum.inv_sum);

    // Store primary header at +0x0000 and mirror backup header at +0x0200.
    std::memcpy(&raw_image_[kHeaderPrimaryOff], hdr.data(), kHeaderSliceBytes);
    std::memcpy(&raw_image_[kHeaderBackupOff], hdr.data(), kHeaderSliceBytes);
}

bool VjCardMemCard::verify_dir_block(uint32_t block_idx, uint16_t& out_update_cnt) const noexcept {
    const size_t base = static_cast<size_t>(block_idx) * kSectorSize;
    if (base + kSectorSize > raw_image_.size()) {
        return false;
    }
    const uint8_t* blk = &raw_image_[base];
    const auto csum = compute_gc_card_checksums(std::span<const uint8_t>(blk, kDirSumOff));
    if (rd_be16(&blk[kDirSumOff]) != csum.sum || rd_be16(&blk[kDirInvSumOff]) != csum.inv_sum) {
        return false;
    }
    out_update_cnt = rd_be16(&blk[kDirUpdateCntOff]);
    return true;
}

bool VjCardMemCard::verify_fat_block(uint32_t block_idx, uint16_t& out_update_cnt) const noexcept {
    const size_t base = static_cast<size_t>(block_idx) * kSectorSize;
    if (base + kSectorSize > raw_image_.size()) {
        return false;
    }
    const uint8_t* blk = &raw_image_[base];
    const auto csum = compute_gc_card_checksums(std::span<const uint8_t>(blk + kFatUpdateCntOff, kSectorSize - kFatUpdateCntOff));
    if (rd_be16(&blk[kFatSumOff]) != csum.sum || rd_be16(&blk[kFatInvSumOff]) != csum.inv_sum) {
        return false;
    }
    out_update_cnt = rd_be16(&blk[kFatUpdateCntOff]);
    return true;
}

uint16_t VjCardMemCard::fat_get(uint32_t fat_block, uint16_t block_idx) const noexcept {
    if (block_idx < kSystemBlocks || block_idx >= total_blocks_) {
        return kFatBadBlock;
    }
    const size_t pos = static_cast<size_t>(fat_block) * kSectorSize +
                       kFatTableOff + static_cast<size_t>(block_idx - kSystemBlocks) * 2u;
    return rd_be16(&raw_image_[pos]);
}

void VjCardMemCard::fat_set(uint32_t fat_block, uint16_t block_idx, uint16_t val) noexcept {
    if (block_idx < kSystemBlocks || block_idx >= total_blocks_) {
        return;
    }
    const size_t pos = static_cast<size_t>(fat_block) * kSectorSize +
                       kFatTableOff + static_cast<size_t>(block_idx - kSystemBlocks) * 2u;
    wr_be16(&raw_image_[pos], val);
}

uint16_t VjCardMemCard::count_free_blocks_in_fat(uint32_t fat_block) const noexcept {
    uint16_t free_cnt = 0u;
    for (uint16_t b = static_cast<uint16_t>(kSystemBlocks); b < static_cast<uint16_t>(total_blocks_); ++b) {
        if (fat_get(fat_block, b) == kFatFree) {
            ++free_cnt;
        }
    }
    return free_cnt;
}

uint16_t VjCardMemCard::count_bad_blocks_in_fat(uint32_t fat_block) const noexcept {
    uint16_t bad_cnt = 0u;
    for (uint16_t b = static_cast<uint16_t>(kSystemBlocks); b < static_cast<uint16_t>(total_blocks_); ++b) {
        if (fat_get(fat_block, b) == kFatBadBlock) {
            ++bad_cnt;
        }
    }
    return bad_cnt;
}

void VjCardMemCard::stamp_and_mirror_dir() {
    uint8_t* active = &raw_image_[static_cast<size_t>(active_dir_blk_) * kSectorSize];
    const uint16_t next_cnt = static_cast<uint16_t>(rd_be16(&active[kDirUpdateCntOff]) + 1u);
    wr_be16(&active[kDirUpdateCntOff], next_cnt);
    const auto csum = compute_gc_card_checksums(std::span<const uint8_t>(active, kDirSumOff));
    wr_be16(&active[kDirSumOff], csum.sum);
    wr_be16(&active[kDirInvSumOff], csum.inv_sum);

    const uint32_t backup_blk = (active_dir_blk_ == 1u) ? 2u : 1u;
    std::memcpy(&raw_image_[static_cast<size_t>(backup_blk) * kSectorSize], active, kSectorSize);
}

void VjCardMemCard::stamp_and_mirror_fat() {
    uint8_t* active = &raw_image_[static_cast<size_t>(active_fat_blk_) * kSectorSize];
    const uint16_t next_cnt = static_cast<uint16_t>(rd_be16(&active[kFatUpdateCntOff]) + 1u);
    wr_be16(&active[kFatUpdateCntOff], next_cnt);
    wr_be16(&active[kFatFreeCntOff], count_free_blocks_in_fat(active_fat_blk_));
    const auto csum = compute_gc_card_checksums(std::span<const uint8_t>(active + kFatUpdateCntOff, kSectorSize - kFatUpdateCntOff));
    wr_be16(&active[kFatSumOff], csum.sum);
    wr_be16(&active[kFatInvSumOff], csum.inv_sum);

    const uint32_t backup_blk = (active_fat_blk_ == 3u) ? 4u : 3u;
    std::memcpy(&raw_image_[static_cast<size_t>(backup_blk) * kSectorSize], active, kSectorSize);
}

CardResult VjCardMemCard::format(bool preserve_bad_blocks) {
    if (!mounted_) {
        return CardResult::NoCard;
    }
    std::vector<uint16_t> saved_bad_blocks;
    if (preserve_bad_blocks && raw_image_.size() == static_cast<size_t>(total_blocks_) * kSectorSize) {
        uint16_t dummy_cnt = 0u;
        if (verify_fat_block(active_fat_blk_, dummy_cnt)) {
            for (uint16_t b = static_cast<uint16_t>(kSystemBlocks); b < static_cast<uint16_t>(total_blocks_); ++b) {
                if (fat_get(active_fat_blk_, b) == kFatBadBlock) {
                    saved_bad_blocks.push_back(b);
                }
            }
        }
    }

    raw_image_.assign(static_cast<size_t>(total_blocks_) * kSectorSize, 0xFFu);
    active_dir_blk_ = 1u;
    active_fat_blk_ = 3u;

    write_header_block();

    // Initialize empty Dir block (all 0xFF entries, update counter = 0)
    uint8_t* dir1 = &raw_image_[1u * kSectorSize];
    std::memset(dir1, 0xFF, kSectorSize);
    wr_be16(&dir1[kDirUpdateCntOff], 0u);
    stamp_and_mirror_dir();

    // Initialize empty FAT block (0x0000 = free, re-apply preserved bad blocks)
    uint8_t* fat3 = &raw_image_[3u * kSectorSize];
    std::memset(fat3, 0x00, kSectorSize);
    wr_be16(&fat3[kFatUpdateCntOff], 0u);
    wr_be16(&fat3[kFatLastAllocOff], static_cast<uint16_t>(kSystemBlocks));
    for (uint16_t b : saved_bad_blocks) {
        fat_set(3u, b, kFatBadBlock);
    }
    stamp_and_mirror_fat();

    return flush();
}

CardResult VjCardMemCard::mount(
    const std::string& image_path,
    const std::string& game_id,
    bool create_if_missing,
    uint32_t total_blocks,
    int32_t chan) {
    if (image_path.empty()) {
        return CardResult::IoError;
    }
    if (total_blocks != kCard59TotalBlocks && total_blocks != kCard251TotalBlocks) {
        total_blocks = kCard59TotalBlocks;
    }

    image_path_     = image_path;
    active_game_id_ = normalize_game_id(game_id);
    chan_           = chan;
    total_blocks_   = total_blocks;
    mounted_        = false;

    std::error_code ec;
    const fs::path p(image_path_);
    if (fs::exists(p, ec) && fs::is_regular_file(p, ec)) {
        std::ifstream in(p, std::ios::binary);
        if (!in.is_open()) {
            return CardResult::IoError;
        }
        raw_image_.assign((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        if (raw_image_.size() == static_cast<size_t>(kCard251TotalBlocks) * kSectorSize) {
            total_blocks_ = kCard251TotalBlocks;
        } else if (raw_image_.size() == static_cast<size_t>(kCard59TotalBlocks) * kSectorSize) {
            total_blocks_ = kCard59TotalBlocks;
        } else {
            return CardResult::Broken;
        }
        mounted_ = true;
        return check(nullptr);
    }

    if (!create_if_missing) {
        return CardResult::NoCard;
    }

    mounted_ = true;
    return format(false);
}

CardResult VjCardMemCard::unmount() {
    if (!mounted_) {
        return CardResult::NoCard;
    }
    const CardResult fr = flush();
    mounted_ = false;
    return fr;
}

CardResult VjCardMemCard::check(CardCheckReport* out_report) {
    if (!mounted_) {
        return CardResult::NoCard;
    }
    CardCheckReport rep{};
    bool dirty = false;

    // 1. Verify Header primary (+0x0000) & backup (+0x0200), auto-recovering single-copy corruption.
    rep.header_primary_ok = verify_header_slice(kHeaderPrimaryOff);
    rep.header_backup_ok  = verify_header_slice(kHeaderBackupOff);
    if (!rep.header_primary_ok && rep.header_backup_ok) {
        std::memcpy(&raw_image_[kHeaderPrimaryOff], &raw_image_[kHeaderBackupOff], kHeaderSliceBytes);
        rep.header_primary_ok = true;
        rep.header_recovered  = true;
        dirty = true;
    } else if (rep.header_primary_ok && !rep.header_backup_ok) {
        std::memcpy(&raw_image_[kHeaderBackupOff], &raw_image_[kHeaderPrimaryOff], kHeaderSliceBytes);
        rep.header_backup_ok = true;
        rep.header_recovered = true;
        dirty = true;
    } else if (!rep.header_primary_ok && !rep.header_backup_ok) {
        if (out_report) *out_report = rep;
        return CardResult::Broken;
    }

    // 2. Verify Dir A (block 1) & Dir B (block 2).
    uint16_t dir_a_cnt = 0u;
    uint16_t dir_b_cnt = 0u;
    rep.dir_a_ok = verify_dir_block(1u, dir_a_cnt);
    rep.dir_b_ok = verify_dir_block(2u, dir_b_cnt);
    if (rep.dir_a_ok && rep.dir_b_ok) {
        active_dir_blk_ = is_newer_u16(dir_b_cnt, dir_a_cnt) ? 2u : 1u;
    } else if (rep.dir_a_ok && !rep.dir_b_ok) {
        active_dir_blk_ = 1u;
        std::memcpy(&raw_image_[2u * kSectorSize], &raw_image_[1u * kSectorSize], kSectorSize);
        rep.dir_b_ok      = true;
        rep.dir_recovered = true;
        dirty = true;
    } else if (!rep.dir_a_ok && rep.dir_b_ok) {
        active_dir_blk_ = 2u;
        std::memcpy(&raw_image_[1u * kSectorSize], &raw_image_[2u * kSectorSize], kSectorSize);
        rep.dir_a_ok      = true;
        rep.dir_recovered = true;
        dirty = true;
    } else {
        if (out_report) *out_report = rep;
        return CardResult::Broken;
    }
    rep.active_dir_block = active_dir_blk_;

    // 3. Verify FAT A (block 3) & FAT B (block 4).
    uint16_t fat_a_cnt = 0u;
    uint16_t fat_b_cnt = 0u;
    rep.fat_a_ok = verify_fat_block(3u, fat_a_cnt);
    rep.fat_b_ok = verify_fat_block(4u, fat_b_cnt);
    if (rep.fat_a_ok && rep.fat_b_ok) {
        active_fat_blk_ = is_newer_u16(fat_b_cnt, fat_a_cnt) ? 4u : 3u;
    } else if (rep.fat_a_ok && !rep.fat_b_ok) {
        active_fat_blk_ = 3u;
        std::memcpy(&raw_image_[4u * kSectorSize], &raw_image_[3u * kSectorSize], kSectorSize);
        rep.fat_b_ok      = true;
        rep.fat_recovered = true;
        dirty = true;
    } else if (!rep.fat_a_ok && rep.fat_b_ok) {
        active_fat_blk_ = 4u;
        std::memcpy(&raw_image_[3u * kSectorSize], &raw_image_[4u * kSectorSize], kSectorSize);
        rep.fat_a_ok      = true;
        rep.fat_recovered = true;
        dirty = true;
    } else {
        if (out_report) *out_report = rep;
        return CardResult::Broken;
    }
    rep.active_fat_block = active_fat_blk_;

    // 4. Validate all active directory entry FAT chains and ensure none overlap bad blocks.
    const uint8_t* dir = &raw_image_[static_cast<size_t>(active_dir_blk_) * kSectorSize];
    for (uint32_t i = 0u; i < kMaxDirEntries; ++i) {
        const uint8_t* ent = dir + static_cast<size_t>(i) * kDirEntryBytes;
        if (ent[0] == 0xFFu) continue;
        const uint16_t first_blk = rd_be16(&ent[0x36u]);
        const uint16_t blk_cnt   = rd_be16(&ent[0x38u]);
        std::vector<uint16_t> chain;
        if (!collect_chain(first_blk, blk_cnt, chain)) {
            if (out_report) *out_report = rep;
            return CardResult::Broken;
        }
        ++rep.valid_file_entries;
    }

    rep.free_blocks = count_free_blocks_in_fat(active_fat_blk_);
    rep.bad_blocks  = count_bad_blocks_in_fat(active_fat_blk_);

    if (dirty) {
        const CardResult fr = flush();
        if (fr != CardResult::Ready) {
            if (out_report) *out_report = rep;
            return fr;
        }
    }

    if (out_report) *out_report = rep;
    return CardResult::Ready;
}

CardResult VjCardMemCard::free_blocks(int32_t& out_bytes_not_used, int32_t& out_files_not_used) const noexcept {
    if (!mounted_) {
        return CardResult::NoCard;
    }
    const uint16_t free_blks = count_free_blocks_in_fat(active_fat_blk_);
    int32_t free_entries = 0;
    const uint8_t* dir = &raw_image_[static_cast<size_t>(active_dir_blk_) * kSectorSize];
    for (uint32_t i = 0u; i < kMaxDirEntries; ++i) {
        if (dir[static_cast<size_t>(i) * kDirEntryBytes] == 0xFFu) {
            ++free_entries;
        }
    }
    out_bytes_not_used = static_cast<int32_t>(free_blks) * static_cast<int32_t>(kSectorSize);
    out_files_not_used = free_entries;
    return CardResult::Ready;
}

int32_t VjCardMemCard::find_dir_entry_for_active_game(const std::string& filename) const {
    if (!mounted_ || filename.empty() || filename.size() > kMaxFileNameLen) {
        return -1;
    }
    const uint8_t* dir = &raw_image_[static_cast<size_t>(active_dir_blk_) * kSectorSize];
    for (uint32_t i = 0u; i < kMaxDirEntries; ++i) {
        const uint8_t* ent = dir + static_cast<size_t>(i) * kDirEntryBytes;
        if (ent[0] == 0xFFu) continue;
        if (std::memcmp(ent, active_game_id_.data(), 6u) != 0) continue;
        size_t len = 0u;
        while (len < kMaxFileNameLen && ent[0x08u + len] != 0u) ++len;
        if (len == filename.size() && std::memcmp(&ent[0x08u], filename.data(), len) == 0) {
            return static_cast<int32_t>(i);
        }
    }
    return -1;
}

bool VjCardMemCard::allocate_chain(uint16_t blocks_needed, uint16_t& out_first_block) {
    if (blocks_needed == 0u || count_free_blocks_in_fat(active_fat_blk_) < blocks_needed) {
        return false;
    }
    std::vector<uint16_t> chosen;
    chosen.reserve(blocks_needed);
    for (uint16_t b = static_cast<uint16_t>(kSystemBlocks);
         b < static_cast<uint16_t>(total_blocks_) && chosen.size() < blocks_needed;
         ++b) {
        if (fat_get(active_fat_blk_, b) == kFatFree) {
            chosen.push_back(b);
        }
    }
    if (chosen.size() != blocks_needed) {
        return false;
    }
    for (size_t i = 0u; i < chosen.size(); ++i) {
        const uint16_t next = (i + 1u < chosen.size()) ? chosen[i + 1u] : kFatEof;
        fat_set(active_fat_blk_, chosen[i], next);
        std::memset(&raw_image_[static_cast<size_t>(chosen[i]) * kSectorSize], 0x00, kSectorSize);
    }
    wr_be16(&raw_image_[static_cast<size_t>(active_fat_blk_) * kSectorSize + kFatLastAllocOff], chosen.back());
    out_first_block = chosen.front();
    return true;
}

void VjCardMemCard::free_chain(uint16_t first_block, uint16_t expected_blocks) {
    uint16_t cur = first_block;
    for (uint16_t step = 0u; step < expected_blocks; ++step) {
        if (cur < kSystemBlocks || cur >= total_blocks_) break;
        const uint16_t next = fat_get(active_fat_blk_, cur);
        if (next != kFatBadBlock) {
            fat_set(active_fat_blk_, cur, kFatFree);
        }
        if (next == kFatEof || next == kFatFree || next == kFatBadBlock) break;
        cur = next;
    }
}

bool VjCardMemCard::collect_chain(uint16_t first_block, uint16_t expected_blocks, std::vector<uint16_t>& out_blocks) const {
    out_blocks.clear();
    if (expected_blocks == 0u || expected_blocks > total_blocks_ - kSystemBlocks) {
        return false;
    }
    out_blocks.reserve(expected_blocks);
    uint16_t cur = first_block;
    for (uint16_t step = 0u; step < expected_blocks; ++step) {
        if (cur < kSystemBlocks || cur >= total_blocks_) {
            return false;
        }
        const uint16_t next = fat_get(active_fat_blk_, cur);
        if (next == kFatFree || next == kFatBadBlock) {
            return false;
        }
        out_blocks.push_back(cur);
        if (step + 1u == expected_blocks) {
            return next == kFatEof;
        }
        cur = next;
    }
    return false;
}

CardResult VjCardMemCard::create(const std::string& filename, uint32_t byte_size, CardFileHandle& out_handle) {
    if (!mounted_) return CardResult::NoCard;
    if (filename.empty() || filename.size() > kMaxFileNameLen) return CardResult::NameTooLong;
    if (byte_size == 0u) return CardResult::Limit;
    if (find_dir_entry_for_active_game(filename) >= 0) return CardResult::Exist;

    // Locate free directory slot
    uint8_t* dir = &raw_image_[static_cast<size_t>(active_dir_blk_) * kSectorSize];
    int32_t free_slot = -1;
    for (uint32_t i = 0u; i < kMaxDirEntries; ++i) {
        if (dir[static_cast<size_t>(i) * kDirEntryBytes] == 0xFFu) {
            free_slot = static_cast<int32_t>(i);
            break;
        }
    }
    if (free_slot < 0) return CardResult::NoEnt;

    const uint32_t blocks_needed_u32 = (byte_size + kSectorSize - 1u) / kSectorSize;
    if (blocks_needed_u32 > total_blocks_ - kSystemBlocks) {
        return CardResult::InsSpace;
    }
    uint16_t first_block = 0u;
    if (!allocate_chain(static_cast<uint16_t>(blocks_needed_u32), first_block)) {
        return CardResult::InsSpace;
    }

    uint8_t* ent = dir + static_cast<size_t>(free_slot) * kDirEntryBytes;
    std::memset(ent, 0x00, kDirEntryBytes);
    std::memcpy(&ent[0x00u], active_game_id_.data(), 6u);
    ent[0x07u] = 0x00u; // banner flags
    std::memcpy(&ent[0x08u], filename.data(), filename.size());
    wr_be32(&ent[0x28u], ++logical_clock_);
    ent[0x30u] = 0x04u; // read/write permission
    wr_be16(&ent[0x36u], first_block);
    wr_be16(&ent[0x38u], static_cast<uint16_t>(blocks_needed_u32));
    wr_be32(&ent[0x3Cu], byte_size);

    stamp_and_mirror_dir();
    stamp_and_mirror_fat();
    const CardResult fr = flush();
    if (fr != CardResult::Ready) return fr;

    out_handle.chan      = chan_;
    out_handle.file_no   = free_slot;
    out_handle.offset    = 0u;
    out_handle.byte_size = byte_size;
    out_handle.game_id   = active_game_id_;
    out_handle.filename  = filename;
    out_handle.is_open   = true;
    return CardResult::Ready;
}

CardResult VjCardMemCard::open(const std::string& filename, CardFileHandle& out_handle) const {
    if (!mounted_) return CardResult::NoCard;
    if (filename.empty() || filename.size() > kMaxFileNameLen) return CardResult::NameTooLong;
    const int32_t slot = find_dir_entry_for_active_game(filename);
    if (slot < 0) return CardResult::NoFile;

    const uint8_t* ent = &raw_image_[static_cast<size_t>(active_dir_blk_) * kSectorSize +
                                     static_cast<size_t>(slot) * kDirEntryBytes];
    const uint16_t blk_cnt = rd_be16(&ent[0x38u]);
    const uint32_t byte_len = rd_be32(&ent[0x3Cu]);

    out_handle.chan      = chan_;
    out_handle.file_no   = slot;
    out_handle.offset    = 0u;
    out_handle.byte_size = (byte_len > 0u) ? byte_len : static_cast<uint32_t>(blk_cnt) * kSectorSize;
    out_handle.game_id   = active_game_id_;
    out_handle.filename  = filename;
    out_handle.is_open   = true;
    return CardResult::Ready;
}

CardResult VjCardMemCard::read(const CardFileHandle& handle, uint8_t* dst, uint32_t length, uint32_t offset) const {
    if (!mounted_) return CardResult::NoCard;
    if (!handle.is_open || handle.file_no < 0 || static_cast<uint32_t>(handle.file_no) >= kMaxDirEntries) {
        return CardResult::NoFile;
    }
    if (length == 0u) return CardResult::Ready;
    if (!dst) return CardResult::IoError;

    const uint8_t* ent = &raw_image_[static_cast<size_t>(active_dir_blk_) * kSectorSize +
                                     static_cast<size_t>(handle.file_no) * kDirEntryBytes];
    if (ent[0] == 0xFFu) return CardResult::NoFile;
    if (std::memcmp(ent, handle.game_id.data(), 6u) != 0) return CardResult::NoPerm;

    const uint16_t first_blk = rd_be16(&ent[0x36u]);
    const uint16_t blk_cnt   = rd_be16(&ent[0x38u]);
    const uint64_t cap_bytes = static_cast<uint64_t>(blk_cnt) * kSectorSize;
    if (static_cast<uint64_t>(offset) + static_cast<uint64_t>(length) > cap_bytes) {
        return CardResult::Limit;
    }

    std::vector<uint16_t> chain;
    if (!collect_chain(first_blk, blk_cnt, chain)) {
        return CardResult::Broken;
    }

    uint32_t rem = length;
    uint32_t cur_off = offset;
    uint32_t dst_pos = 0u;
    while (rem > 0u) {
        const size_t blk_i    = static_cast<size_t>(cur_off / kSectorSize);
        const uint32_t in_blk = cur_off % kSectorSize;
        const uint32_t chunk  = (std::min)(rem, kSectorSize - in_blk);
        const size_t raw_off  = static_cast<size_t>(chain[blk_i]) * kSectorSize + in_blk;
        std::memcpy(dst + dst_pos, &raw_image_[raw_off], chunk);
        rem     -= chunk;
        cur_off += chunk;
        dst_pos += chunk;
    }
    return CardResult::Ready;
}

CardResult VjCardMemCard::write(const CardFileHandle& handle, const uint8_t* src, uint32_t length, uint32_t offset) {
    if (!mounted_) return CardResult::NoCard;
    if (!handle.is_open || handle.file_no < 0 || static_cast<uint32_t>(handle.file_no) >= kMaxDirEntries) {
        return CardResult::NoFile;
    }
    if (length == 0u) return CardResult::Ready;
    if (!src) return CardResult::IoError;

    uint8_t* ent = &raw_image_[static_cast<size_t>(active_dir_blk_) * kSectorSize +
                               static_cast<size_t>(handle.file_no) * kDirEntryBytes];
    if (ent[0] == 0xFFu) return CardResult::NoFile;
    if (std::memcmp(ent, handle.game_id.data(), 6u) != 0) return CardResult::NoPerm;

    const uint16_t first_blk = rd_be16(&ent[0x36u]);
    const uint16_t blk_cnt   = rd_be16(&ent[0x38u]);
    const uint64_t cap_bytes = static_cast<uint64_t>(blk_cnt) * kSectorSize;
    if (static_cast<uint64_t>(offset) + static_cast<uint64_t>(length) > cap_bytes) {
        return CardResult::Limit;
    }

    std::vector<uint16_t> chain;
    if (!collect_chain(first_blk, blk_cnt, chain)) {
        return CardResult::Broken;
    }

    uint32_t rem = length;
    uint32_t cur_off = offset;
    uint32_t src_pos = 0u;
    while (rem > 0u) {
        const size_t blk_i    = static_cast<size_t>(cur_off / kSectorSize);
        const uint32_t in_blk = cur_off % kSectorSize;
        const uint32_t chunk  = (std::min)(rem, kSectorSize - in_blk);
        const size_t raw_off  = static_cast<size_t>(chain[blk_i]) * kSectorSize + in_blk;
        std::memcpy(&raw_image_[raw_off], src + src_pos, chunk);
        rem     -= chunk;
        cur_off += chunk;
        src_pos += chunk;
    }

    wr_be32(&ent[0x28u], ++logical_clock_);
    stamp_and_mirror_dir();
    return flush();
}

CardResult VjCardMemCard::delete_file(const std::string& filename) {
    if (!mounted_) return CardResult::NoCard;
    const int32_t slot = find_dir_entry_for_active_game(filename);
    if (slot < 0) return CardResult::NoFile;

    uint8_t* ent = &raw_image_[static_cast<size_t>(active_dir_blk_) * kSectorSize +
                               static_cast<size_t>(slot) * kDirEntryBytes];
    const uint16_t first_blk = rd_be16(&ent[0x36u]);
    const uint16_t blk_cnt   = rd_be16(&ent[0x38u]);

    free_chain(first_blk, blk_cnt);
    std::memset(ent, 0xFF, kDirEntryBytes);

    stamp_and_mirror_dir();
    stamp_and_mirror_fat();
    return flush();
}

CardResult VjCardMemCard::close(CardFileHandle& handle) const noexcept {
    handle.is_open = false;
    handle.file_no = -1;
    return CardResult::Ready;
}

CardResult VjCardMemCard::mark_bad_block(uint16_t block_index) {
    if (!mounted_) return CardResult::NoCard;
    if (block_index < kSystemBlocks || block_index >= total_blocks_) {
        return CardResult::Limit;
    }
    const uint16_t cur = fat_get(active_fat_blk_, block_index);
    if (cur != kFatFree && cur != kFatBadBlock) {
        return CardResult::Busy;
    }
    fat_set(active_fat_blk_, block_index, kFatBadBlock);
    stamp_and_mirror_fat();
    return flush();
}

uint16_t VjCardMemCard::bad_block_count() const noexcept {
    if (!mounted_) return 0u;
    return count_bad_blocks_in_fat(active_fat_blk_);
}

std::vector<CardDirEntryInfo> VjCardMemCard::list_files(bool all_regions) const {
    std::vector<CardDirEntryInfo> out;
    if (!mounted_) return out;
    const uint8_t* dir = &raw_image_[static_cast<size_t>(active_dir_blk_) * kSectorSize];
    for (uint32_t i = 0u; i < kMaxDirEntries; ++i) {
        const uint8_t* ent = dir + static_cast<size_t>(i) * kDirEntryBytes;
        if (ent[0] == 0xFFu) continue;
        std::string gid(reinterpret_cast<const char*>(&ent[0x00u]), 6u);
        if (!all_regions && gid != active_game_id_) continue;
        size_t len = 0u;
        while (len < kMaxFileNameLen && ent[0x08u + len] != 0u) ++len;
        CardDirEntryInfo info{};
        info.file_no     = static_cast<int32_t>(i);
        info.game_id     = std::move(gid);
        info.filename.assign(reinterpret_cast<const char*>(&ent[0x08u]), len);
        info.mod_time    = rd_be32(&ent[0x28u]);
        info.first_block = rd_be16(&ent[0x36u]);
        info.block_count = rd_be16(&ent[0x38u]);
        info.byte_length = rd_be32(&ent[0x3Cu]);
        out.push_back(std::move(info));
    }
    return out;
}

CardResult VjCardMemCard::flush() {
    if (!mounted_ || image_path_.empty()) {
        return CardResult::NoCard;
    }
    std::error_code ec;
    const fs::path p(image_path_);
    if (p.has_parent_path()) {
        fs::create_directories(p.parent_path(), ec);
    }
    const fs::path tmp_path = p.string() + ".tmp";
    {
        std::ofstream out(tmp_path, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            return CardResult::IoError;
        }
        out.write(reinterpret_cast<const char*>(raw_image_.data()), static_cast<std::streamsize>(raw_image_.size()));
        if (!out.good()) {
            return CardResult::IoError;
        }
    }
    fs::rename(tmp_path, p, ec);
    if (ec) {
        // Fallback overwrite if cross-device or target exists on Windows
        fs::remove(p, ec);
        ec.clear();
        fs::rename(tmp_path, p, ec);
        if (ec) {
            return CardResult::IoError;
        }
    }
    return CardResult::Ready;
}

} // namespace vj::runtime
