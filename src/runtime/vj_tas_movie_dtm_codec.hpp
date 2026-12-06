#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Deterministic TAS Input Movie Serializer
// (RLE Controller Stream + Periodic MEM1 CRC32 Desync Canaries)
// Standalone C++20; uses distinct TasDtm* identifiers.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace vj::runtime {

inline constexpr uint32_t kTasDtmMagic = 0x564A544Du; // "VJTM"
inline constexpr uint16_t kTasDtmVersion = 1u;

enum class TasDtmStatus : uint8_t {
    Ok = 0u,
    BufferTooSmall,
    InvalidMagic,
    UnsupportedVersion,
    CorruptPayload,
    ChecksumMismatch,
    GameIdMismatch,
    FileIoError
};

struct TasDtmPadFrame {
    uint16_t buttons = 0u;
    int8_t stick_x = 0;
    int8_t stick_y = 0;
    int8_t c_stick_x = 0;
    int8_t c_stick_y = 0;
    uint8_t trigger_l = 0u;
    uint8_t trigger_r = 0u;

    [[nodiscard]] bool operator==(const TasDtmPadFrame& o) const noexcept {
        return buttons == o.buttons &&
               stick_x == o.stick_x && stick_y == o.stick_y &&
               c_stick_x == o.c_stick_x && c_stick_y == o.c_stick_y &&
               trigger_l == o.trigger_l && trigger_r == o.trigger_r;
    }
};

struct TasDtmCanary {
    uint32_t frame_index = 0u;
    uint32_t mem1_crc32 = 0u;
};

struct TasDtmMovie {
    std::string game_id; // 6-char GameCube ID, e.g. "GVFJ08"
    uint64_t start_seed = 0ull;
    std::vector<TasDtmPadFrame> frames;
    std::vector<TasDtmCanary> canaries;
};

struct TasDtmDecodeResult {
    TasDtmStatus status = TasDtmStatus::BufferTooSmall;
    TasDtmMovie movie{};
    uint32_t rle_run_count = 0u;
};

struct TasDtmCanaryCheck {
    bool has_canary = false;
    bool matched = true;
    uint32_t frame_index = 0u;
    uint32_t expected_crc32 = 0u;
    uint32_t actual_crc32 = 0u;
};

class VjTasMovieDtmCodec {
public:
    [[nodiscard]] static uint32_t compute_crc32(std::span<const uint8_t> data) noexcept;

    [[nodiscard]] static std::vector<uint8_t> serialize(
        const TasDtmMovie& movie,
        uint32_t* out_rle_runs = nullptr
    );

    [[nodiscard]] static TasDtmDecodeResult deserialize(
        std::span<const uint8_t> bytes,
        const std::string& expected_game_id = {}
    );

    [[nodiscard]] static TasDtmStatus save_to_file(
        const std::filesystem::path& path,
        const TasDtmMovie& movie
    );

    [[nodiscard]] static TasDtmDecodeResult load_from_file(
        const std::filesystem::path& path,
        const std::string& expected_game_id = {}
    );

    [[nodiscard]] static TasDtmCanaryCheck verify_canary(
        const TasDtmMovie& movie,
        uint32_t frame_index,
        uint32_t actual_mem1_crc32
    ) noexcept;
};

} // namespace vj::runtime
