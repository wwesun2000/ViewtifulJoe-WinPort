#include "vj_vulkan_pipeline_cache_io.hpp"

#include <fstream>

namespace vj::gfx {

VkPipeCacheStatus VjVulkanPipelineCacheIo::parse_header(
    std::span<const uint8_t> blob,
    VkPipeCacheHeader& out_header
) noexcept {
    if (blob.size() < kVkPipeCacheMinHeaderBytes) {
        return VkPipeCacheStatus::TruncatedHeader;
    }
    if (blob.size() > kVkPipeCacheMaxBlobBytes) {
        return VkPipeCacheStatus::OversizedBlob;
    }

    VkPipeCacheHeader hdr{};
    hdr.header_size    = read_le32(&blob[0u]);
    hdr.header_version = read_le32(&blob[4u]);
    hdr.vendor_id      = read_le32(&blob[8u]);
    hdr.device_id      = read_le32(&blob[12u]);
    for (size_t i = 0u; i < kVkPipeCacheUuidBytes; ++i) {
        hdr.uuid[i] = blob[16u + i];
    }

    if (hdr.header_size < kVkPipeCacheMinHeaderBytes || hdr.header_size > blob.size()) {
        return VkPipeCacheStatus::InvalidHeaderSize;
    }
    if (hdr.header_version != kVkPipeCacheHeaderVersionOne) {
        return VkPipeCacheStatus::UnsupportedVersion;
    }

    out_header = hdr;
    return VkPipeCacheStatus::Ok;
}

VkPipeCacheStatus VjVulkanPipelineCacheIo::validate_blob_for_device(
    std::span<const uint8_t> blob,
    const VkPipeCacheDeviceIdentity& expected_device,
    VkPipeCacheHeader* out_header
) noexcept {
    VkPipeCacheHeader hdr{};
    const VkPipeCacheStatus parse_st = parse_header(blob, hdr);
    if (parse_st != VkPipeCacheStatus::Ok) {
        return parse_st;
    }
    if (out_header != nullptr) {
        *out_header = hdr;
    }
    if (hdr.vendor_id != expected_device.vendor_id) {
        return VkPipeCacheStatus::VendorMismatch;
    }
    if (hdr.device_id != expected_device.device_id) {
        return VkPipeCacheStatus::DeviceMismatch;
    }
    if (hdr.uuid != expected_device.uuid) {
        return VkPipeCacheStatus::UuidMismatch;
    }
    return VkPipeCacheStatus::Ok;
}

std::vector<uint8_t> VjVulkanPipelineCacheIo::build_blob(
    const VkPipeCacheDeviceIdentity& identity,
    std::span<const uint8_t> driver_payload
) {
    std::vector<uint8_t> out(kVkPipeCacheMinHeaderBytes + driver_payload.size(), uint8_t{0u});
    write_le32(&out[0u], kVkPipeCacheMinHeaderBytes);
    write_le32(&out[4u], kVkPipeCacheHeaderVersionOne);
    write_le32(&out[8u], identity.vendor_id);
    write_le32(&out[12u], identity.device_id);
    for (size_t i = 0u; i < kVkPipeCacheUuidBytes; ++i) {
        out[16u + i] = identity.uuid[i];
    }
    for (size_t i = 0u; i < driver_payload.size(); ++i) {
        out[kVkPipeCacheMinHeaderBytes + i] = driver_payload[i];
    }
    return out;
}

bool VjVulkanPipelineCacheIo::save_atomic(
    const std::filesystem::path& target_path,
    std::span<const uint8_t> blob,
    std::string& out_err
) {
    out_err.clear();
    VkPipeCacheHeader hdr{};
    const VkPipeCacheStatus st = parse_header(blob, hdr);
    if (st != VkPipeCacheStatus::Ok) {
        out_err = std::string("refusing to save invalid pipeline cache blob: ")
                + std::string(status_to_string(st));
        return false;
    }

    std::error_code ec;
    const auto parent = target_path.parent_path();
    if (!parent.empty()) {
        std::filesystem::create_directories(parent, ec);
        if (ec) {
            out_err = "failed to create parent directory";
            return false;
        }
    }

    std::filesystem::path temp_path = target_path;
    temp_path += ".tmp";

    {
        std::ofstream ofs(temp_path, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            out_err = "failed to open temp cache file for writing";
            return false;
        }
        ofs.write(reinterpret_cast<const char*>(blob.data()), static_cast<std::streamsize>(blob.size()));
        ofs.flush();
        const bool write_ok = ofs.good();
        ofs.close();
        if (!write_ok) {
            std::filesystem::remove(temp_path, ec);
            out_err = "failed while writing temp cache file";
            return false;
        }
    }

    // Replace target atomically (remove old target first if rename fails on Windows)
    std::filesystem::rename(temp_path, target_path, ec);
    if (ec) {
        std::error_code rm_ec;
        std::filesystem::remove(target_path, rm_ec);
        ec.clear();
        std::filesystem::rename(temp_path, target_path, ec);
        if (ec) {
            std::filesystem::remove(temp_path, rm_ec);
            out_err = "failed to atomically replace target cache file";
            return false;
        }
    }

    return true;
}

VkPipeCacheLoadResult VjVulkanPipelineCacheIo::load_validated(
    const std::filesystem::path& target_path,
    const VkPipeCacheDeviceIdentity& expected_device
) {
    VkPipeCacheLoadResult res{};
    std::error_code ec;
    if (!std::filesystem::exists(target_path, ec) || ec) {
        res.status        = VkPipeCacheStatus::FileNotFound;
        res.error_message = "pipeline cache file not found";
        return res;
    }

    const auto file_size = std::filesystem::file_size(target_path, ec);
    if (ec) {
        res.status        = VkPipeCacheStatus::IoError;
        res.error_message = "failed to query file size";
        return res;
    }
    if (file_size > kVkPipeCacheMaxBlobBytes) {
        res.status        = VkPipeCacheStatus::OversizedBlob;
        res.error_message = "pipeline cache exceeds safety cap";
        return res;
    }

    std::vector<uint8_t> bytes(static_cast<size_t>(file_size), uint8_t{0u});
    {
        std::ifstream ifs(target_path, std::ios::binary);
        if (!ifs.is_open()) {
            res.status        = VkPipeCacheStatus::IoError;
            res.error_message = "failed to open cache file";
            return res;
        }
        if (!bytes.empty()) {
            ifs.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
            if (!ifs) {
                ifs.close();
                res.status        = VkPipeCacheStatus::IoError;
                res.error_message = "short read on pipeline cache file";
                return res;
            }
        }
        ifs.close();
    }

    res.status = validate_blob_for_device(bytes, expected_device, &res.header);
    if (res.status == VkPipeCacheStatus::Ok) {
        res.blob = std::move(bytes);
    } else {
        res.error_message = std::string(status_to_string(res.status));
    }
    return res;
}

std::string_view VjVulkanPipelineCacheIo::status_to_string(VkPipeCacheStatus status) noexcept {
    switch (status) {
        case VkPipeCacheStatus::Ok:                 return "Ok";
        case VkPipeCacheStatus::FileNotFound:       return "FileNotFound";
        case VkPipeCacheStatus::IoError:            return "IoError";
        case VkPipeCacheStatus::TruncatedHeader:    return "TruncatedHeader";
        case VkPipeCacheStatus::InvalidHeaderSize:  return "InvalidHeaderSize";
        case VkPipeCacheStatus::UnsupportedVersion: return "UnsupportedVersion";
        case VkPipeCacheStatus::VendorMismatch:     return "VendorMismatch";
        case VkPipeCacheStatus::DeviceMismatch:     return "DeviceMismatch";
        case VkPipeCacheStatus::UuidMismatch:       return "UuidMismatch";
        case VkPipeCacheStatus::OversizedBlob:      return "OversizedBlob";
        default:                                    return "Unknown";
    }
}

uint32_t VjVulkanPipelineCacheIo::read_le32(const uint8_t* ptr) noexcept {
    return static_cast<uint32_t>(ptr[0u]) |
           (static_cast<uint32_t>(ptr[1u]) << 8u) |
           (static_cast<uint32_t>(ptr[2u]) << 16u) |
           (static_cast<uint32_t>(ptr[3u]) << 24u);
}

void VjVulkanPipelineCacheIo::write_le32(uint8_t* dst, uint32_t val) noexcept {
    dst[0u] = static_cast<uint8_t>(val & 0xFFu);
    dst[1u] = static_cast<uint8_t>((val >> 8u) & 0xFFu);
    dst[2u] = static_cast<uint8_t>((val >> 16u) & 0xFFu);
    dst[3u] = static_cast<uint8_t>((val >> 24u) & 0xFFu);
}

} // namespace vj::gfx
