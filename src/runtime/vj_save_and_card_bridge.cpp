#include "vj_save_and_card_bridge.hpp"

// Isolate VjCardMemCard's standalone VjProgressRecord::VjDifficulty enum name from
// VjSaveManager's VjDifficulty enum in the same namespace (zero ABI impact on VjCardMemCard).
#define VjDifficulty VjCardProgressDifficulty_InternalAlias
#include "vj_card_memcard.hpp"
#undef VjDifficulty

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <system_error>

namespace vj::runtime {

namespace {

inline constexpr uint32_t kBridgeBlockMagic = 0x564A4342u; // "VJCB"
inline constexpr size_t   kBridgeHeaderSize = 12u;         // magic(4) + payload_len(4) + crc32(4)

} // namespace

VjSaveAndCardBridge::VjSaveAndCardBridge(const SaveCardBridgeConfig& cfg)
    : cfg_(cfg),
      card_(std::make_unique<VjCardMemCard>()) {
    if (cfg_.save_filename.empty()) {
        cfg_.save_filename = kVjCardSaveFileName;
    }
    if (cfg_.game_id.empty()) {
        cfg_.game_id = "GVFJ08";
    }
    if (cfg_.total_blocks == 0u) {
        cfg_.total_blocks = kVjCardDefaultBlocks;
    }
}

VjSaveAndCardBridge::~VjSaveAndCardBridge() = default;

void VjSaveAndCardBridge::write_be32(uint8_t* dst, uint32_t val) noexcept {
    dst[0] = static_cast<uint8_t>((val >> 24u) & 0xFFu);
    dst[1] = static_cast<uint8_t>((val >> 16u) & 0xFFu);
    dst[2] = static_cast<uint8_t>((val >> 8u) & 0xFFu);
    dst[3] = static_cast<uint8_t>(val & 0xFFu);
}

uint32_t VjSaveAndCardBridge::read_be32(const uint8_t* src) noexcept {
    return (static_cast<uint32_t>(src[0]) << 24u) |
           (static_cast<uint32_t>(src[1]) << 16u) |
           (static_cast<uint32_t>(src[2]) << 8u) |
           static_cast<uint32_t>(src[3]);
}

std::vector<uint8_t> VjSaveAndCardBridge::pack_card_block(
    const std::vector<uint8_t>& vjs_payload,
    uint32_t& out_crc32
) {
    out_crc32 = VjSaveManager::compute_crc32(vjs_payload);
    const size_t raw_size = kBridgeHeaderSize + vjs_payload.size();
    const size_t padded_size =
        ((raw_size + kVjCardSectorBytes - 1u) / kVjCardSectorBytes) * kVjCardSectorBytes;

    std::vector<uint8_t> block(padded_size, uint8_t{0});
    write_be32(block.data() + 0u, kBridgeBlockMagic);
    write_be32(block.data() + 4u, static_cast<uint32_t>(vjs_payload.size()));
    write_be32(block.data() + 8u, out_crc32);
    if (!vjs_payload.empty()) {
        std::copy(vjs_payload.begin(), vjs_payload.end(), block.begin() + static_cast<std::ptrdiff_t>(kBridgeHeaderSize));
    }
    return block;
}

bool VjSaveAndCardBridge::unpack_card_block(
    std::span<const uint8_t> block_bytes,
    std::vector<uint8_t>& out_payload,
    uint32_t& out_crc32,
    std::string& out_err
) {
    if (block_bytes.size() < kBridgeHeaderSize) {
        out_err = "CARD block too small for VJCB header.";
        return false;
    }
    const uint32_t magic = read_be32(block_bytes.data() + 0u);
    if (magic != kBridgeBlockMagic) {
        out_err = "Invalid VJCB magic in VJOE_SAVE block.";
        return false;
    }
    const uint32_t payload_len = read_be32(block_bytes.data() + 4u);
    const uint32_t stored_crc = read_be32(block_bytes.data() + 8u);
    if (static_cast<size_t>(payload_len) > block_bytes.size() - kBridgeHeaderSize) {
        out_err = "VJOE_SAVE payload length exceeds CARD block size.";
        return false;
    }

    const std::span<const uint8_t> payload_span = block_bytes.subspan(kBridgeHeaderSize, payload_len);
    const uint32_t calc_crc = VjSaveManager::compute_crc32(payload_span);
    if (calc_crc != stored_crc) {
        out_err = "VJOE_SAVE CRC32 mismatch.";
        return false;
    }

    out_payload.assign(payload_span.begin(), payload_span.end());
    out_crc32 = stored_crc;
    out_err.clear();
    return true;
}

bool VjSaveAndCardBridge::copy_file_atomic_closed(
    const std::filesystem::path& src,
    const std::filesystem::path& dst,
    std::string& out_err
) {
    std::vector<uint8_t> bytes;
    {
        std::ifstream in(src, std::ios::binary);
        if (!in.is_open()) {
            out_err = "Failed to open source file for atomic copy.";
            return false;
        }
        in.seekg(0, std::ios::end);
        const std::streamoff sz = in.tellg();
        in.seekg(0, std::ios::beg);
        if (sz > 0) {
            bytes.resize(static_cast<size_t>(sz));
            in.read(reinterpret_cast<char*>(bytes.data()), sz);
        }
        in.close();
    }

    const std::filesystem::path tmp = std::filesystem::path(dst.string() + ".tmp");
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            out_err = "Failed to open staging .tmp file.";
            return false;
        }
        if (!bytes.empty()) {
            out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        }
        out.flush();
        out.close();
        if (!out) {
            out_err = "Failed writing staging .tmp file.";
            return false;
        }
    }

    std::error_code ec;
    std::filesystem::remove(dst, ec);
    ec.clear();
    std::filesystem::rename(tmp, dst, ec);
    if (ec) {
        std::error_code rm_ec;
        std::filesystem::remove(tmp, rm_ec);
        out_err = "Failed promoting staging .tmp file to target.";
        return false;
    }
    out_err.clear();
    return true;
}

std::filesystem::path VjSaveAndCardBridge::resolved_card_path() const {
    return std::filesystem::path(
        resolve_card_save_path(cfg_.saves_root.string(), cfg_.game_id, cfg_.card_slot_chan)
    );
}

std::filesystem::path VjSaveAndCardBridge::resolved_backup_path() const {
    return VjSaveManager::backup_path_for(resolved_card_path());
}

bool VjSaveAndCardBridge::is_mounted() const noexcept {
    return card_ != nullptr && card_->is_mounted();
}

bool VjSaveAndCardBridge::unmount() {
    if (!is_mounted()) {
        return true;
    }
    return card_->unmount() == CardResult::Ready;
}

void VjSaveAndCardBridge::reset_slots() noexcept {
    save_mgr_.reset();
}

SaveCardSyncReport VjSaveAndCardBridge::load_from_mounted_card() {
    SaveCardSyncReport rep{};
    rep.image_path = resolved_card_path().string();
    rep.backup_path = resolved_backup_path().string();

    CardCheckReport check_rep{};
    const CardResult chk = card_->check(&check_rep);
    rep.card_checked_ok = (chk == CardResult::Ready);
    if (!rep.card_checked_ok) {
        rep.message = "CARDCheck failed on mounted memory card.";
        return rep;
    }

    CardFileHandle fh{};
    const CardResult open_res = card_->open(cfg_.save_filename, fh);
    if (open_res == CardResult::NoFile || open_res == CardResult::NoEnt) {
        save_mgr_.reset();
        rep.ok = true;
        rep.message = "Card mounted cleanly; no existing VJOE_SAVE file yet.";
        return rep;
    }
    if (open_res != CardResult::Ready) {
        rep.message = "Failed to open VJOE_SAVE file on mounted card.";
        return rep;
    }

    std::vector<uint8_t> block_buf(fh.byte_size, uint8_t{0});
    const CardResult rd = card_->read(fh, block_buf.data(), fh.byte_size, 0u);
    (void)card_->close(fh);
    if (rd != CardResult::Ready) {
        rep.message = "Failed to read VJOE_SAVE block from mounted card.";
        return rep;
    }

    std::vector<uint8_t> payload;
    std::string unpack_err;
    if (!unpack_card_block(block_buf, payload, rep.payload_crc32, unpack_err)) {
        rep.message = unpack_err;
        return rep;
    }

    const SaveLoadReport load_rep = save_mgr_.deserialize(payload);
    if (!load_rep.ok) {
        rep.message = load_rep.message.empty() ? std::string("VjSaveManager::deserialize failed.") : load_rep.message;
        return rep;
    }

    rep.ok = true;
    rep.payload_bytes = static_cast<uint32_t>(payload.size());
    rep.message = "Loaded VJOE_SAVE from mounted CARD cleanly.";
    return rep;
}

SaveCardSyncReport VjSaveAndCardBridge::mount_and_load() {
    const std::filesystem::path img_path = resolved_card_path();
    const std::filesystem::path bak_path = resolved_backup_path();

    std::error_code dir_ec;
    if (!img_path.parent_path().empty()) {
        std::filesystem::create_directories(img_path.parent_path(), dir_ec);
    }

    if (card_->is_mounted()) {
        (void)card_->unmount();
    }

    const CardResult mnt = card_->mount(
        img_path.string(),
        cfg_.game_id,
        true,
        cfg_.total_blocks,
        cfg_.card_slot_chan
    );

    if (mnt == CardResult::Ready) {
        SaveCardSyncReport primary_rep = load_from_mounted_card();
        if (primary_rep.ok) {
            return primary_rep;
        }
    }

    // Attempt atomic .bak rollback if backup exists
    std::error_code exists_ec;
    if (std::filesystem::exists(bak_path, exists_ec)) {
        if (card_->is_mounted()) {
            (void)card_->unmount();
        }
        std::string copy_err;
        if (copy_file_atomic_closed(bak_path, img_path, copy_err)) {
            const CardResult remnt = card_->mount(
                img_path.string(),
                cfg_.game_id,
                false,
                cfg_.total_blocks,
                cfg_.card_slot_chan
            );
            if (remnt == CardResult::Ready) {
                SaveCardSyncReport bak_rep = load_from_mounted_card();
                if (bak_rep.ok) {
                    bak_rep.recovered_from_backup = true;
                    bak_rep.message = "Recovered VJOE_SAVE cleanly from .bak backup.";
                    return bak_rep;
                }
            }
        }
    }

    SaveCardSyncReport fail{};
    fail.image_path = img_path.string();
    fail.backup_path = bak_path.string();
    fail.message = "Failed to mount or validate VJOE_SAVE and no valid .bak backup was available.";
    return fail;
}

SaveCardSyncReport VjSaveAndCardBridge::commit_to_card() {
    SaveCardSyncReport rep{};
    const std::filesystem::path img_path = resolved_card_path();
    const std::filesystem::path bak_path = resolved_backup_path();
    rep.image_path = img_path.string();
    rep.backup_path = bak_path.string();

    if (!card_->is_mounted()) {
        const SaveCardSyncReport mnt_rep = mount_and_load();
        if (!mnt_rep.ok) {
            return mnt_rep;
        }
    }

    // Rotate existing on-disk card image to .bak before mutating primary
    std::error_code exists_ec;
    if (std::filesystem::exists(img_path, exists_ec)) {
        std::string bak_err;
        (void)copy_file_atomic_closed(img_path, bak_path, bak_err);
    }

    const std::vector<uint8_t> vjs_payload = save_mgr_.serialize();
    uint32_t crc32 = 0u;
    const std::vector<uint8_t> block_bytes = pack_card_block(vjs_payload, crc32);

    CardFileHandle fh{};
    CardResult open_res = card_->open(cfg_.save_filename, fh);
    if (open_res == CardResult::Ready && fh.byte_size != static_cast<uint32_t>(block_bytes.size())) {
        (void)card_->close(fh);
        (void)card_->delete_file(cfg_.save_filename);
        open_res = CardResult::NoFile;
    }

    if (open_res != CardResult::Ready) {
        const CardResult cr = card_->create(
            cfg_.save_filename,
            static_cast<uint32_t>(block_bytes.size()),
            fh
        );
        if (cr != CardResult::Ready) {
            rep.message = "Failed to create VJOE_SAVE on virtual CARD.";
            return rep;
        }
    }

    const CardResult wr = card_->write(fh, block_bytes.data(), static_cast<uint32_t>(block_bytes.size()), 0u);
    (void)card_->close(fh);
    if (wr != CardResult::Ready) {
        rep.message = "Failed to write VJOE_SAVE block to virtual CARD.";
        return rep;
    }

    const CardResult fl = card_->flush();
    if (fl != CardResult::Ready) {
        rep.message = "Failed to flush virtual CARD image to disk.";
        return rep;
    }

    // Ensure .bak exists even on the very first commit
    if (!std::filesystem::exists(bak_path, exists_ec)) {
        std::string bak_err;
        (void)copy_file_atomic_closed(img_path, bak_path, bak_err);
    }

    rep.ok = true;
    rep.card_checked_ok = true;
    rep.payload_bytes = static_cast<uint32_t>(vjs_payload.size());
    rep.payload_crc32 = crc32;
    rep.message = "Committed VJOE_SAVE to virtual CARD and rotated .bak cleanly.";
    return rep;
}

SaveCardSyncReport VjSaveAndCardBridge::remount_and_verify() {
    (void)unmount();
    return mount_and_load();
}

} // namespace vj::runtime
