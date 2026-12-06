#include "vj_screenshot_png_bmp_writer.hpp"

#include <algorithm>
#include <array>
#include <fstream>

namespace vj::gfx {

namespace {

constexpr std::array<uint8_t, 8u> kPngSignature = {
    0x89u, 0x50u, 0x4Eu, 0x47u, 0x0Du, 0x0Au, 0x1Au, 0x0Au
};

} // namespace

uint32_t VjScreenshotPngBmpWriter::compute_crc32(std::span<const uint8_t> data) noexcept {
    uint32_t crc = 0xFFFFFFFFu;
    for (const uint8_t b : data) {
        crc ^= static_cast<uint32_t>(b);
        for (int bit = 0; bit < 8; ++bit) {
            const uint32_t mask = static_cast<uint32_t>(-(static_cast<int32_t>(crc & 1u)));
            crc = (crc >> 1u) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

uint32_t VjScreenshotPngBmpWriter::compute_adler32(std::span<const uint8_t> data) noexcept {
    constexpr uint32_t kModAdler = 65521u;
    uint32_t s1 = 1u;
    uint32_t s2 = 0u;
    for (const uint8_t b : data) {
        s1 = (s1 + static_cast<uint32_t>(b)) % kModAdler;
        s2 = (s2 + s1) % kModAdler;
    }
    return (s2 << 16u) | s1;
}

bool VjScreenshotPngBmpWriter::encode_png(
    uint32_t width,
    uint32_t height,
    ShotWriterPixelFormat fmt,
    std::span<const uint8_t> pixels,
    std::vector<uint8_t>& out_png,
    std::string& out_err
) {
    out_png.clear();
    out_err.clear();

    if (width == 0u || height == 0u || width > kMaxImageDim || height > kMaxImageDim) {
        out_err = "invalid image dimensions";
        return false;
    }
    const size_t expected_bytes = static_cast<size_t>(width) * static_cast<size_t>(height) * 4u;
    if (pixels.size() < expected_bytes) {
        out_err = "pixel buffer too small";
        return false;
    }

    // Build raw filtered scanlines (filter=0 per row, RGBA8 byte order)
    const size_t row_bytes = static_cast<size_t>(width) * 4u;
    std::vector<uint8_t> raw_scanlines;
    raw_scanlines.reserve(static_cast<size_t>(height) * (row_bytes + 1u));
    for (uint32_t y = 0u; y < height; ++y) {
        raw_scanlines.push_back(uint8_t{0u}); // Filter type 0 (None)
        const size_t row_off = static_cast<size_t>(y) * row_bytes;
        for (uint32_t x = 0u; x < width; ++x) {
            const size_t p = row_off + static_cast<size_t>(x) * 4u;
            if (fmt == ShotWriterPixelFormat::Rgba8) {
                raw_scanlines.push_back(pixels[p + 0u]);
                raw_scanlines.push_back(pixels[p + 1u]);
                raw_scanlines.push_back(pixels[p + 2u]);
                raw_scanlines.push_back(pixels[p + 3u]);
            } else {
                // BGRA8 -> RGBA8
                raw_scanlines.push_back(pixels[p + 2u]);
                raw_scanlines.push_back(pixels[p + 1u]);
                raw_scanlines.push_back(pixels[p + 0u]);
                raw_scanlines.push_back(pixels[p + 3u]);
            }
        }
    }

    // Wrap raw scanlines in a valid zlib stream using uncompressed DEFLATE stored blocks
    std::vector<uint8_t> zlib_data;
    zlib_data.reserve(raw_scanlines.size() + 64u);
    zlib_data.push_back(0x78u); // CMF: deflate, 32K window
    zlib_data.push_back(0x01u); // FLG: no preset dict, check bits valid (0x7801 % 31 == 0)

    size_t offset = 0u;
    const size_t total = raw_scanlines.size();
    while (offset < total) {
        const size_t chunk_len = std::min<size_t>(65535u, total - offset);
        const bool is_final = (offset + chunk_len >= total);
        zlib_data.push_back(is_final ? uint8_t{0x01u} : uint8_t{0x00u});
        const uint16_t len16  = static_cast<uint16_t>(chunk_len);
        const uint16_t nlen16 = static_cast<uint16_t>(~len16);
        append_le16(zlib_data, len16);
        append_le16(zlib_data, nlen16);
        zlib_data.insert(
            zlib_data.end(),
            raw_scanlines.begin() + static_cast<std::ptrdiff_t>(offset),
            raw_scanlines.begin() + static_cast<std::ptrdiff_t>(offset + chunk_len)
        );
        offset += chunk_len;
    }
    append_be32(zlib_data, compute_adler32(raw_scanlines));

    // Assemble PNG file
    out_png.insert(out_png.end(), kPngSignature.begin(), kPngSignature.end());

    std::vector<uint8_t> ihdr;
    ihdr.reserve(13u);
    append_be32(ihdr, width);
    append_be32(ihdr, height);
    ihdr.push_back(8u); // bit depth
    ihdr.push_back(6u); // RGBA
    ihdr.push_back(0u); // compression
    ihdr.push_back(0u); // filter
    ihdr.push_back(0u); // interlace
    append_png_chunk(out_png, "IHDR", ihdr);
    append_png_chunk(out_png, "IDAT", zlib_data);
    append_png_chunk(out_png, "IEND", {});
    return true;
}

bool VjScreenshotPngBmpWriter::encode_bmp(
    uint32_t width,
    uint32_t height,
    ShotWriterPixelFormat fmt,
    ShotWriterBmpDepth depth,
    std::span<const uint8_t> pixels,
    std::vector<uint8_t>& out_bmp,
    std::string& out_err
) {
    out_bmp.clear();
    out_err.clear();

    if (width == 0u || height == 0u || width > kMaxImageDim || height > kMaxImageDim) {
        out_err = "invalid image dimensions";
        return false;
    }
    const size_t expected_in = static_cast<size_t>(width) * static_cast<size_t>(height) * 4u;
    if (pixels.size() < expected_in) {
        out_err = "pixel buffer too small";
        return false;
    }

    const uint32_t bpp         = (depth == ShotWriterBmpDepth::Bpp32) ? 32u : 24u;
    const uint32_t bytes_px    = bpp / 8u;
    const uint32_t unpadded    = width * bytes_px;
    const uint32_t row_stride  = (unpadded + 3u) & ~3u;
    const uint32_t pixel_bytes = row_stride * height;
    const uint32_t file_size   = 54u + pixel_bytes;

    out_bmp.reserve(file_size);
    // BITMAPFILEHEADER (14 bytes)
    out_bmp.push_back('B');
    out_bmp.push_back('M');
    append_le32(out_bmp, file_size);
    append_le16(out_bmp, 0u);
    append_le16(out_bmp, 0u);
    append_le32(out_bmp, 54u);

    // BITMAPINFOHEADER (40 bytes)
    append_le32(out_bmp, 40u);
    append_le32(out_bmp, width);
    append_le32(out_bmp, height); // Positive = bottom-up DIB
    append_le16(out_bmp, 1u);
    append_le16(out_bmp, static_cast<uint16_t>(bpp));
    append_le32(out_bmp, 0u); // BI_RGB
    append_le32(out_bmp, pixel_bytes);
    append_le32(out_bmp, 2835u);
    append_le32(out_bmp, 2835u);
    append_le32(out_bmp, 0u);
    append_le32(out_bmp, 0u);

    const uint32_t pad_bytes = row_stride - unpadded;
    for (uint32_t row = 0u; row < height; ++row) {
        const uint32_t src_y = height - 1u - row;
        const size_t row_off = static_cast<size_t>(src_y) * static_cast<size_t>(width) * 4u;
        for (uint32_t x = 0u; x < width; ++x) {
            const size_t p = row_off + static_cast<size_t>(x) * 4u;
            uint8_t r = 0u, g = 0u, b = 0u, a = 255u;
            if (fmt == ShotWriterPixelFormat::Rgba8) {
                r = pixels[p + 0u];
                g = pixels[p + 1u];
                b = pixels[p + 2u];
                a = pixels[p + 3u];
            } else {
                b = pixels[p + 0u];
                g = pixels[p + 1u];
                r = pixels[p + 2u];
                a = pixels[p + 3u];
            }
            out_bmp.push_back(b);
            out_bmp.push_back(g);
            out_bmp.push_back(r);
            if (depth == ShotWriterBmpDepth::Bpp32) {
                out_bmp.push_back(a);
            }
        }
        for (uint32_t k = 0u; k < pad_bytes; ++k) {
            out_bmp.push_back(uint8_t{0u});
        }
    }
    return true;
}

bool VjScreenshotPngBmpWriter::write_png_file(
    const std::filesystem::path& path,
    uint32_t width,
    uint32_t height,
    ShotWriterPixelFormat fmt,
    std::span<const uint8_t> pixels,
    std::string& out_err
) {
    std::vector<uint8_t> bytes;
    if (!encode_png(width, height, fmt, pixels, bytes, out_err)) {
        return false;
    }
    return write_bytes_to_file(path, bytes, out_err);
}

bool VjScreenshotPngBmpWriter::write_bmp_file(
    const std::filesystem::path& path,
    uint32_t width,
    uint32_t height,
    ShotWriterPixelFormat fmt,
    ShotWriterBmpDepth depth,
    std::span<const uint8_t> pixels,
    std::string& out_err
) {
    std::vector<uint8_t> bytes;
    if (!encode_bmp(width, height, fmt, depth, pixels, bytes, out_err)) {
        return false;
    }
    return write_bytes_to_file(path, bytes, out_err);
}

bool VjScreenshotPngBmpWriter::verify_png_stream(
    std::span<const uint8_t> png_bytes,
    uint32_t* out_width,
    uint32_t* out_height
) noexcept {
    if (png_bytes.size() < 8u + 12u) {
        return false;
    }
    for (size_t i = 0u; i < 8u; ++i) {
        if (png_bytes[i] != kPngSignature[i]) {
            return false;
        }
    }

    bool saw_ihdr = false;
    bool saw_idat = false;
    bool saw_iend = false;
    size_t pos = 8u;

    while (pos + 12u <= png_bytes.size()) {
        const uint32_t len = read_be32(&png_bytes[pos]);
        const size_t chunk_total = 12u + static_cast<size_t>(len);
        if (pos + chunk_total > png_bytes.size()) {
            return false;
        }
        const uint32_t actual_crc = compute_crc32(png_bytes.subspan(pos + 4u, 4u + static_cast<size_t>(len)));
        const uint32_t stored_crc = read_be32(&png_bytes[pos + 8u + static_cast<size_t>(len)]);
        if (actual_crc != stored_crc) {
            return false;
        }

        const uint8_t* t = &png_bytes[pos + 4u];
        if (t[0u] == 'I' && t[1u] == 'H' && t[2u] == 'D' && t[3u] == 'R') {
            if (len != 13u) return false;
            saw_ihdr = true;
            if (out_width != nullptr)  *out_width  = read_be32(&png_bytes[pos + 8u]);
            if (out_height != nullptr) *out_height = read_be32(&png_bytes[pos + 12u]);
        } else if (t[0u] == 'I' && t[1u] == 'D' && t[2u] == 'A' && t[3u] == 'T') {
            saw_idat = true;
        } else if (t[0u] == 'I' && t[1u] == 'E' && t[2u] == 'N' && t[3u] == 'D') {
            saw_iend = true;
            pos += chunk_total;
            break;
        }
        pos += chunk_total;
    }

    return saw_ihdr && saw_idat && saw_iend && (pos == png_bytes.size());
}

void VjScreenshotPngBmpWriter::append_be32(std::vector<uint8_t>& dst, uint32_t val) {
    dst.push_back(static_cast<uint8_t>((val >> 24u) & 0xFFu));
    dst.push_back(static_cast<uint8_t>((val >> 16u) & 0xFFu));
    dst.push_back(static_cast<uint8_t>((val >> 8u) & 0xFFu));
    dst.push_back(static_cast<uint8_t>(val & 0xFFu));
}

void VjScreenshotPngBmpWriter::append_le16(std::vector<uint8_t>& dst, uint16_t val) {
    dst.push_back(static_cast<uint8_t>(val & 0xFFu));
    dst.push_back(static_cast<uint8_t>((val >> 8u) & 0xFFu));
}

void VjScreenshotPngBmpWriter::append_le32(std::vector<uint8_t>& dst, uint32_t val) {
    dst.push_back(static_cast<uint8_t>(val & 0xFFu));
    dst.push_back(static_cast<uint8_t>((val >> 8u) & 0xFFu));
    dst.push_back(static_cast<uint8_t>((val >> 16u) & 0xFFu));
    dst.push_back(static_cast<uint8_t>((val >> 24u) & 0xFFu));
}

uint32_t VjScreenshotPngBmpWriter::read_be32(const uint8_t* ptr) noexcept {
    return (static_cast<uint32_t>(ptr[0u]) << 24u) |
           (static_cast<uint32_t>(ptr[1u]) << 16u) |
           (static_cast<uint32_t>(ptr[2u]) << 8u) |
           static_cast<uint32_t>(ptr[3u]);
}

void VjScreenshotPngBmpWriter::append_png_chunk(
    std::vector<uint8_t>& dst,
    const char type[4],
    std::span<const uint8_t> payload
) {
    append_be32(dst, static_cast<uint32_t>(payload.size()));
    const size_t crc_start = dst.size();
    dst.push_back(static_cast<uint8_t>(type[0]));
    dst.push_back(static_cast<uint8_t>(type[1]));
    dst.push_back(static_cast<uint8_t>(type[2]));
    dst.push_back(static_cast<uint8_t>(type[3]));
    dst.insert(dst.end(), payload.begin(), payload.end());
    const uint32_t crc = compute_crc32(
        std::span<const uint8_t>(dst.data() + crc_start, 4u + payload.size())
    );
    append_be32(dst, crc);
}

bool VjScreenshotPngBmpWriter::write_bytes_to_file(
    const std::filesystem::path& path,
    std::span<const uint8_t> data,
    std::string& out_err
) {
    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) {
        out_err = "failed to open output screenshot file";
        return false;
    }
    ofs.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    ofs.flush();
    const bool ok = ofs.good();
    ofs.close();
    if (!ok) {
        out_err = "failed while writing screenshot file";
    }
    return ok;
}

} // namespace vj::gfx
