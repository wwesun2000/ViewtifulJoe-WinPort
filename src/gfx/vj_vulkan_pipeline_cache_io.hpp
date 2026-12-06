#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Vulkan VkPipelineCache Binary Header Validator
// & Atomic Disk Cache I/O
// Standalone C++20, zero Vulkan SDK / <windows.h> header dependency.
// Uses distinct VkPipeCache* identifiers to coexist cleanly with
// vj_tev_shader_cache.hpp and vj_config.hpp.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vj::gfx {

inline constexpr uint32_t kVkPipeCacheHeaderVersionOne = 1u;
inline constexpr uint32_t kVkPipeCacheMinHeaderBytes   = 32u;
inline constexpr size_t   kVkPipeCacheUuidBytes        = 16u;
inline constexpr size_t   kVkPipeCacheMaxBlobBytes     = 64u * 1024u * 1024u; // 64 MiB safety cap

enum class VkPipeCacheStatus : uint8_t {
    Ok                 = 0u,
    FileNotFound       = 1u,
    IoError            = 2u,
    TruncatedHeader    = 3u,
    InvalidHeaderSize  = 4u,
    UnsupportedVersion = 5u,
    VendorMismatch     = 6u,
    DeviceMismatch     = 7u,
    UuidMismatch       = 8u,
    OversizedBlob      = 9u
};

struct VkPipeCacheDeviceIdentity {
    uint32_t                                vendor_id = 0u;
    uint32_t                                device_id = 0u;
    std::array<uint8_t, kVkPipeCacheUuidBytes> uuid{};
};

struct VkPipeCacheHeader {
    uint32_t                                header_size    = kVkPipeCacheMinHeaderBytes;
    uint32_t                                header_version = kVkPipeCacheHeaderVersionOne;
    uint32_t                                vendor_id      = 0u;
    uint32_t                                device_id      = 0u;
    std::array<uint8_t, kVkPipeCacheUuidBytes> uuid{};
};

struct VkPipeCacheLoadResult {
    VkPipeCacheStatus    status = VkPipeCacheStatus::Ok;
    VkPipeCacheHeader    header{};
    std::vector<uint8_t> blob;
    std::string          error_message;
};

class VjVulkanPipelineCacheIo {
public:
    // Parses a 32-byte little-endian VkPipelineCacheHeaderVersionOne from raw bytes.
    [[nodiscard]] static VkPipeCacheStatus parse_header(
        std::span<const uint8_t> blob,
        VkPipeCacheHeader& out_header
    ) noexcept;

    // Validates a raw pipeline cache blob against the active GPU vendor/device/UUID.
    [[nodiscard]] static VkPipeCacheStatus validate_blob_for_device(
        std::span<const uint8_t> blob,
        const VkPipeCacheDeviceIdentity& expected_device,
        VkPipeCacheHeader* out_header = nullptr
    ) noexcept;

    // Builds a synthetic valid VkPipelineCache binary blob (32-byte header + payload).
    [[nodiscard]] static std::vector<uint8_t> build_blob(
        const VkPipeCacheDeviceIdentity& identity,
        std::span<const uint8_t> driver_payload
    );

    // Atomically writes a validated pipeline cache blob via temp_file -> rename/replace.
    static bool save_atomic(
        const std::filesystem::path& target_path,
        std::span<const uint8_t> blob,
        std::string& out_err
    );

    // Loads and validates a pipeline cache blob from disk against `expected_device`.
    [[nodiscard]] static VkPipeCacheLoadResult load_validated(
        const std::filesystem::path& target_path,
        const VkPipeCacheDeviceIdentity& expected_device
    );

    [[nodiscard]] static std::string_view status_to_string(VkPipeCacheStatus status) noexcept;

private:
    static uint32_t read_le32(const uint8_t* ptr) noexcept;
    static void write_le32(uint8_t* dst, uint32_t val) noexcept;
};

} // namespace vj::gfx
