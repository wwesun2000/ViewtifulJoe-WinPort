#include "../../src/gfx/vj_vulkan_pipeline_cache_io.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check((expr), #expr)

} // namespace

int main() {
    using namespace vj::gfx;

    VkPipeCacheDeviceIdentity gpu_a{};
    gpu_a.vendor_id = 0x10DEu;
    gpu_a.device_id = 0x2684u;
    gpu_a.uuid      = {1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 9u, 10u, 11u, 12u, 13u, 14u, 15u, 16u};

    const std::array<uint8_t, 8u> payload{0xDEu, 0xADu, 0xBEu, 0xEFu, 0x11u, 0x22u, 0x33u, 0x44u};
    const std::vector<uint8_t> blob = VjVulkanPipelineCacheIo::build_blob(gpu_a, payload);

    // 1. Header parsing & device validation
    VkPipeCacheHeader hdr{};
    VJ_CHECK(blob.size() == kVkPipeCacheMinHeaderBytes + payload.size());
    VJ_CHECK(VjVulkanPipelineCacheIo::parse_header(blob, hdr) == VkPipeCacheStatus::Ok);
    VJ_CHECK(hdr.header_size == kVkPipeCacheMinHeaderBytes);
    VJ_CHECK(hdr.header_version == kVkPipeCacheHeaderVersionOne);
    VJ_CHECK(hdr.vendor_id == gpu_a.vendor_id);
    VJ_CHECK(hdr.device_id == gpu_a.device_id);
    VJ_CHECK(hdr.uuid == gpu_a.uuid);
    VJ_CHECK(VjVulkanPipelineCacheIo::validate_blob_for_device(blob, gpu_a) == VkPipeCacheStatus::Ok);

    // 2. Truncated header, invalid header size, unsupported version
    VJ_CHECK(VjVulkanPipelineCacheIo::parse_header(
        std::span<const uint8_t>(blob.data(), 16u), hdr
    ) == VkPipeCacheStatus::TruncatedHeader);

    std::vector<uint8_t> bad_sz = blob;
    bad_sz[0u] = 12u; // < 32
    VJ_CHECK(VjVulkanPipelineCacheIo::parse_header(bad_sz, hdr) == VkPipeCacheStatus::InvalidHeaderSize);

    std::vector<uint8_t> bad_ver = blob;
    bad_ver[4u] = 2u;
    VJ_CHECK(VjVulkanPipelineCacheIo::parse_header(bad_ver, hdr) == VkPipeCacheStatus::UnsupportedVersion);

    // 3. Vendor, Device, and UUID mismatch invalidation
    VkPipeCacheDeviceIdentity diff_vendor = gpu_a;
    diff_vendor.vendor_id = 0x1002u;
    VJ_CHECK(VjVulkanPipelineCacheIo::validate_blob_for_device(blob, diff_vendor) == VkPipeCacheStatus::VendorMismatch);

    VkPipeCacheDeviceIdentity diff_device = gpu_a;
    diff_device.device_id = 0x2704u;
    VJ_CHECK(VjVulkanPipelineCacheIo::validate_blob_for_device(blob, diff_device) == VkPipeCacheStatus::DeviceMismatch);

    VkPipeCacheDeviceIdentity diff_uuid = gpu_a;
    diff_uuid.uuid[15u] ^= 0xFFu;
    VJ_CHECK(VjVulkanPipelineCacheIo::validate_blob_for_device(blob, diff_uuid) == VkPipeCacheStatus::UuidMismatch);

    // 4. Atomic disk save & validated load roundtrip (close streams before remove)
    const std::filesystem::path cache_path =
        std::filesystem::temp_directory_path() / "vj_test_vk_pipeline_cache_io.bin";
    std::error_code ec;
    std::filesystem::remove(cache_path, ec);

    const auto missing = VjVulkanPipelineCacheIo::load_validated(cache_path, gpu_a);
    VJ_CHECK(missing.status == VkPipeCacheStatus::FileNotFound);

    std::string err;
    VJ_CHECK(!VjVulkanPipelineCacheIo::save_atomic(cache_path, bad_ver, err));
    VJ_CHECK(!err.empty());

    VJ_CHECK(VjVulkanPipelineCacheIo::save_atomic(cache_path, blob, err));
    VJ_CHECK(err.empty());
    VJ_CHECK(std::filesystem::exists(cache_path, ec));

    // Verify no leftover .tmp file
    std::filesystem::path tmp_path = cache_path;
    tmp_path += ".tmp";
    VJ_CHECK(!std::filesystem::exists(tmp_path, ec));

    const auto loaded = VjVulkanPipelineCacheIo::load_validated(cache_path, gpu_a);
    VJ_CHECK(loaded.status == VkPipeCacheStatus::Ok);
    VJ_CHECK(loaded.blob == blob);
    VJ_CHECK(loaded.header.device_id == gpu_a.device_id);

    // Reload against mismatched UUID rejects cleanly
    const auto mismatch = VjVulkanPipelineCacheIo::load_validated(cache_path, diff_uuid);
    VJ_CHECK(mismatch.status == VkPipeCacheStatus::UuidMismatch);
    VJ_CHECK(mismatch.blob.empty());

    // Overwrite atomically with updated payload
    const std::array<uint8_t, 4u> payload2{0xCAu, 0xFEu, 0xBAu, 0xBEu};
    const std::vector<uint8_t> blob2 = VjVulkanPipelineCacheIo::build_blob(gpu_a, payload2);
    VJ_CHECK(VjVulkanPipelineCacheIo::save_atomic(cache_path, blob2, err));
    const auto loaded2 = VjVulkanPipelineCacheIo::load_validated(cache_path, gpu_a);
    VJ_CHECK(loaded2.status == VkPipeCacheStatus::Ok);
    VJ_CHECK(loaded2.blob == blob2);
    VJ_CHECK(VjVulkanPipelineCacheIo::status_to_string(VkPipeCacheStatus::UuidMismatch) == "UuidMismatch");

    std::filesystem::remove(cache_path, ec);
    VJ_CHECK(!std::filesystem::exists(cache_path, ec));

    std::cout << "VjVulkanPipelineCacheIo tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
