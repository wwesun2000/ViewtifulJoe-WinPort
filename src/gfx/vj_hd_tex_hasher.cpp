#include "vj_hd_tex_hasher.hpp"

#include <cstdio>

namespace vj::gfx {

VjHdTexHasher::VjHdTexHasher(size_t max_cached) noexcept
    : max_cached_(max_cached < kHdTexHashMaxGpuCachedTextures ? kHdTexHashMaxGpuCachedTextures : max_cached) {}

void VjHdTexHasher::reset(size_t max_cached) {
    max_cached_ = (max_cached == 0u) ? kHdTexHashMaxGpuCachedTextures : max_cached;
    pending_queue_.clear();
    queued_ids_.clear();
    cached_fifo_.clear();
    cached_set_.clear();
    completed_uploads_ = 0ull;
    bytes_uploaded_    = 0ull;
    cache_evictions_   = 0ull;
}

bool VjHdTexHasher::is_paletted_format(HdTexHashFormat fmt) noexcept {
    return fmt == HdTexHashFormat::C4 || fmt == HdTexHashFormat::C8 || fmt == HdTexHashFormat::C14X2;
}

uint32_t VjHdTexHasher::estimate_gc_texture_bytes(
    uint16_t width,
    uint16_t height,
    HdTexHashFormat fmt
) noexcept {
    if (width == 0u || height == 0u) {
        return 0u;
    }
    uint32_t block_w    = 4u;
    uint32_t block_h    = 4u;
    uint32_t block_size = 32u;

    switch (fmt) {
        case HdTexHashFormat::I4:
        case HdTexHashFormat::C4:
        case HdTexHashFormat::CMPR:
            block_w = 8u; block_h = 8u; block_size = 32u;
            break;
        case HdTexHashFormat::I8:
        case HdTexHashFormat::IA4:
        case HdTexHashFormat::C8:
            block_w = 8u; block_h = 4u; block_size = 32u;
            break;
        case HdTexHashFormat::IA8:
        case HdTexHashFormat::RGB565:
        case HdTexHashFormat::RGB5A3:
        case HdTexHashFormat::C14X2:
            block_w = 4u; block_h = 4u; block_size = 32u;
            break;
        case HdTexHashFormat::RGBA8:
            block_w = 4u; block_h = 4u; block_size = 64u;
            break;
    }

    const uint32_t blocks_x = (static_cast<uint32_t>(width) + block_w - 1u) / block_w;
    const uint32_t blocks_y = (static_cast<uint32_t>(height) + block_h - 1u) / block_h;
    return blocks_x * blocks_y * block_size;
}

uint64_t VjHdTexHasher::hash_bytes_fnv1a64(std::span<const uint8_t> bytes) noexcept {
    uint64_t h = 14695981039346656037ull;
    for (uint8_t b : bytes) {
        h ^= static_cast<uint64_t>(b);
        h *= 1099511628211ull;
    }
    return h;
}

HdTexHashKey VjHdTexHasher::compute_texture_key(
    uint16_t width,
    uint16_t height,
    HdTexHashFormat fmt,
    std::span<const uint8_t> texel_bytes,
    std::span<const uint8_t> tlut_bytes
) {
    HdTexHashKey key{};
    key.width       = width;
    key.height      = height;
    key.format      = fmt;
    key.tex_hash    = hash_bytes_fnv1a64(texel_bytes);
    key.is_paletted = is_paletted_format(fmt);
    key.tlut_hash   = key.is_paletted ? hash_bytes_fnv1a64(tlut_bytes) : 0ull;

    char buf[128]{};
    if (key.is_paletted) {
        std::snprintf(
            buf,
            sizeof(buf),
            "tex1_%ux%u_%016llx_%016llx_%u",
            static_cast<unsigned>(width),
            static_cast<unsigned>(height),
            static_cast<unsigned long long>(key.tex_hash),
            static_cast<unsigned long long>(key.tlut_hash),
            static_cast<unsigned>(fmt)
        );
    } else {
        std::snprintf(
            buf,
            sizeof(buf),
            "tex1_%ux%u_%016llx_%u",
            static_cast<unsigned>(width),
            static_cast<unsigned>(height),
            static_cast<unsigned long long>(key.tex_hash),
            static_cast<unsigned>(fmt)
        );
    }
    key.dolphin_id = buf;
    return key;
}

bool VjHdTexHasher::enqueue_upload(const HdTexHashKey& key, uint32_t byte_size, uint8_t priority) {
    if (key.dolphin_id.empty()) {
        return false;
    }
    if (cached_set_.find(key.dolphin_id) != cached_set_.end() ||
        queued_ids_.find(key.dolphin_id) != queued_ids_.end()) {
        return false; // Already cached or queued
    }
    queued_ids_.insert(key.dolphin_id);
    pending_queue_.push_back(HdTexHashUploadRequest{key, byte_size, priority});
    return true;
}

uint32_t VjHdTexHasher::process_frame_budget(uint32_t max_uploads_per_frame, uint32_t max_bytes_per_frame) {
    uint32_t uploaded_cnt   = 0u;
    uint32_t uploaded_bytes = 0u;

    while (!pending_queue_.empty() && uploaded_cnt < max_uploads_per_frame) {
        const auto& front = pending_queue_.front();
        if (uploaded_cnt > 0u && (uploaded_bytes + front.byte_size) > max_bytes_per_frame) {
            break;
        }

        const HdTexHashUploadRequest req = front;
        pending_queue_.pop_front();
        queued_ids_.erase(req.key.dolphin_id);

        if (cached_set_.size() >= max_cached_ && !cached_fifo_.empty()) {
            cached_set_.erase(cached_fifo_.front());
            cached_fifo_.pop_front();
            ++cache_evictions_;
        }

        cached_set_.insert(req.key.dolphin_id);
        cached_fifo_.push_back(req.key.dolphin_id);
        ++uploaded_cnt;
        uploaded_bytes += req.byte_size;
        ++completed_uploads_;
        bytes_uploaded_ += static_cast<uint64_t>(req.byte_size);
    }

    return uploaded_cnt;
}

bool VjHdTexHasher::is_cached(const std::string& dolphin_id) const noexcept {
    return cached_set_.find(dolphin_id) != cached_set_.end();
}

HdTexHashQueueStats VjHdTexHasher::stats() const noexcept {
    HdTexHashQueueStats s{};
    s.max_cached_textures = max_cached_;
    s.cached_textures     = cached_set_.size();
    s.pending_uploads     = pending_queue_.size();
    s.completed_uploads   = completed_uploads_;
    s.bytes_uploaded      = bytes_uploaded_;
    s.cache_evictions     = cache_evictions_;
    return s;
}

} // namespace vj::gfx
