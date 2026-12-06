#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Production Host Wiring:
// Atomic Memory Card + Save Recovery + GVFJ08 Checkpoint Codec + TAS Rewind
// Standalone C++20, zero <windows.h> dependency, MSVC /W4 clean.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "../decompiled/vj_decomp_checkpoint_save_codec.hpp"
#include "vj_card_multislot_broker.hpp"

namespace vj::runtime {

inline constexpr std::string_view kProdSaveGameId       = "GVFJ08";
inline constexpr std::string_view kProdSaveMagic        = "VJSAVE04";
inline constexpr uint16_t         kProdSaveBankVersion  = 1u;
inline constexpr uint32_t         kProdSaveSectorBytes  = kCardBrokerSectorBytes;
inline constexpr std::size_t      kProdRewindDefaultCap = 300u;

struct ProdSaveCardConfig {
    std::filesystem::path saves_root              = "saves";
    std::string           game_id                 = "GVFJ08";
    std::string           save_filename           = "VJOE_SAVE";
    uint8_t               primary_slot            = 0u;
    CardBrokerCapacity    default_capacity        = CardBrokerCapacity::Blocks59;
    uint32_t              hotswap_cooldown_frames = 6u;
    std::size_t           rewind_ring_capacity    = kProdRewindDefaultCap;
};

struct ProdSaveSyncReport {
    bool        ok                    = false;
    bool        recovered_from_backup = false;
    bool        atomic_tmp_committed  = false;
    uint32_t    payload_bytes         = 0u;
    uint32_t    payload_crc32         = 0u;
    std::string primary_path{};
    std::string backup_path{};
    std::string message{};
};

struct ProdCardSlotInfo {
    uint8_t                slot_index      = 0u;
    bool                   mounted         = false;
    bool                   corrupted       = false;
    uint32_t               cooldown_frames = 0u;
    CardBrokerSlotGeometry geometry{};
};

struct ProdTasPadSample {
    uint16_t buttons   = 0u;
    int8_t   stick_x   = 0;
    int8_t   stick_y   = 0;
    int8_t   c_stick_x = 0;
    int8_t   c_stick_y = 0;
    uint8_t  trigger_l = 0u;
    uint8_t  trigger_r = 0u;
};

struct ProdRewindCpuState {
    uint32_t pc  = 0u;
    uint32_t lr  = 0u;
    uint32_t cr  = 0u;
    uint32_t ctr = 0u;
    std::array<uint32_t, 8> gpr_head{};
};

struct ProdRewindFrameSnapshot {
    uint64_t             frame_index = 0ull;
    ProdTasPadSample     pad{};
    ProdRewindCpuState   cpu{};
    uint32_t             mem1_crc32  = 0u;
    std::size_t          mem1_bytes  = 0u;
    std::vector<uint8_t> mem1_image{};
};

struct ProdRewindResult {
    bool     ok             = false;
    uint64_t restored_frame = 0ull;
    uint32_t restored_crc32 = 0u;
    std::string message{};
};

class VjProdSaveCardRecoveryHost {
public:
    explicit VjProdSaveCardRecoveryHost(ProdSaveCardConfig cfg = ProdSaveCardConfig{});

    void reset();

    [[nodiscard]] const ProdSaveCardConfig& config() const noexcept { return cfg_; }

    // ---- Dual-Slot Memory Card Management (Slot A = 0, Slot B = 1) ----
    CardBrokerStatus mount_slot(uint8_t slot, CardBrokerCapacity cap = CardBrokerCapacity::Blocks59);
    CardBrokerStatus unmount_slot(uint8_t slot);
    CardBrokerStatus hotswap_slot(uint8_t slot, CardBrokerCapacity new_cap);
    void step_frame() noexcept;

    CardBrokerStatus write_slot_file(
        uint8_t slot,
        const CardBrokerFileMetadata& meta,
        std::span<const uint8_t> payload,
        bool overwrite = true
    );
    CardBrokerStatus read_slot_file(
        uint8_t slot,
        const std::string& filename,
        std::vector<uint8_t>& out_payload,
        CardBrokerFileMetadata* out_meta = nullptr
    ) const;
    CardBrokerStatus delete_slot_file(uint8_t slot, const std::string& filename);

    bool inject_slot_corruption(uint8_t slot) noexcept;
    CardBrokerStatus recover_corrupted_slot(uint8_t slot);
    [[nodiscard]] ProdCardSlotInfo slot_info(uint8_t slot) const noexcept;

    // ---- GVFJ08 3-Slot Checkpoint Bank & Atomic .tmp/.bak Persistence ----
    [[nodiscard]] const std::array<vj::decompiled::CkptSaveSlotData, vj::decompiled::kCkptSaveSlotCount>&
    checkpoint_bank() const noexcept { return bank_; }

    bool set_checkpoint_slot(std::size_t slot_idx, const vj::decompiled::CkptSaveSlotData& data) noexcept;
    [[nodiscard]] vj::decompiled::CkptSaveSlotData merge_checkpoint_slots(
        const vj::decompiled::CkptSaveSlotData& primary,
        const vj::decompiled::CkptSaveSlotData& secondary
    ) const noexcept;

    [[nodiscard]] static uint32_t compute_crc32(std::span<const uint8_t> data) noexcept;
    [[nodiscard]] static uint16_t blocks_for_bytes(uint32_t byte_size) noexcept;

    static bool encode_checkpoint_bank(
        const std::array<vj::decompiled::CkptSaveSlotData, vj::decompiled::kCkptSaveSlotCount>& slots,
        std::vector<uint8_t>& out_bytes
    );
    [[nodiscard]] static vj::decompiled::CkptSaveDecodeStatus decode_checkpoint_bank(
        std::span<const uint8_t> bytes,
        std::array<vj::decompiled::CkptSaveSlotData, vj::decompiled::kCkptSaveSlotCount>& out_slots
    ) noexcept;

    [[nodiscard]] std::filesystem::path primary_save_path() const;
    [[nodiscard]] std::filesystem::path backup_save_path() const;
    [[nodiscard]] std::filesystem::path temp_save_path() const;

    // Writes GVFJ08 bank atomically via .tmp -> rotate previous healthy primary to .bak -> rename .tmp to primary,
    // and mirrors the payload into the mounted primary Memory Card slot.
    ProdSaveSyncReport commit_atomic_save();

    // Loads GVFJ08 bank from primary file; if missing or CRC/magic/version corrupted, automatically
    // recovers from .bak, restores healthy primary, and mirrors into the mounted primary Memory Card slot.
    ProdSaveSyncReport load_or_recover_save();

    // ---- Ring-Buffered TAS Savestate Rewind Supervisor ----
    bool begin_rewind_session(
        std::span<const uint8_t> initial_mem1,
        const ProdRewindCpuState& initial_cpu,
        uint64_t start_frame = 0ull
    );
    bool capture_rewind_frame(
        uint64_t frame_index,
        const ProdTasPadSample& pad,
        const ProdRewindCpuState& cpu,
        std::span<const uint8_t> mem1_bytes
    );
    ProdRewindResult rewind_to_frame(
        uint64_t target_frame,
        std::vector<uint8_t>& out_mem1,
        ProdRewindCpuState& out_cpu,
        ProdTasPadSample* out_pad = nullptr
    );
    ProdRewindResult rewind_by_frames(
        std::size_t frame_delta,
        std::vector<uint8_t>& out_mem1,
        ProdRewindCpuState& out_cpu,
        ProdTasPadSample* out_pad = nullptr
    );
    [[nodiscard]] bool verify_frame_mem1_crc(
        uint64_t frame_index,
        std::span<const uint8_t> live_mem1
    ) const noexcept;

    [[nodiscard]] std::size_t rewind_ring_size() const noexcept { return rewind_ring_.size(); }
    [[nodiscard]] uint64_t latest_rewind_frame() const noexcept;
    [[nodiscard]] uint64_t oldest_rewind_frame() const noexcept;

private:
    struct StoredCardFile {
        CardBrokerFileMetadata meta{};
        std::vector<uint8_t>   payload{};
    };

    struct InternalSlot {
        bool                                            mounted         = false;
        bool                                            corrupted       = false;
        uint32_t                                        cooldown_frames = 0u;
        CardBrokerCapacity                              capacity        = CardBrokerCapacity::Blocks59;
        std::unordered_map<std::string, StoredCardFile> files{};
    };

    static CardBrokerSlotGeometry compute_geometry(const InternalSlot& s) noexcept;
    static void write_be16(uint8_t* dst, uint16_t val) noexcept;
    static void write_be32(uint8_t* dst, uint32_t val) noexcept;
    static uint16_t read_be16(const uint8_t* src) noexcept;
    static uint32_t read_be32(const uint8_t* src) noexcept;
    static bool encode_single_slot(
        const vj::decompiled::CkptSaveSlotData& slot,
        std::array<uint8_t, vj::decompiled::kCkptSaveRecordBytes>& out_record
    ) noexcept;
    static vj::decompiled::CkptSaveDecodeStatus decode_single_slot(
        std::span<const uint8_t> record,
        vj::decompiled::CkptSaveSlotData& out_slot
    ) noexcept;
    static bool write_file_closed(
        const std::filesystem::path& path,
        std::span<const uint8_t> data,
        std::string& out_err
    );
    static bool read_file_closed(
        const std::filesystem::path& path,
        std::vector<uint8_t>& out_data,
        std::string& out_err
    );
    static bool replace_file_atomic(
        const std::filesystem::path& src_tmp,
        const std::filesystem::path& dst_target,
        std::string& out_err
    );

    ProdSaveCardConfig cfg_{};
    std::array<InternalSlot, kCardBrokerSlotCount> slots_{};
    std::array<vj::decompiled::CkptSaveSlotData, vj::decompiled::kCkptSaveSlotCount> bank_{};
    std::deque<ProdRewindFrameSnapshot> rewind_ring_{};
    bool rewind_active_ = false;
};

} // namespace vj::runtime
