#include "runtime/vj_savestate_delta_compress.hpp"

#include <algorithm>
#include <cstring>

namespace vj::runtime {

VjSavestateDeltaCompress::VjSavestateDeltaCompress(size_t region_bytes) {
    reset(region_bytes);
}

void VjSavestateDeltaCompress::reset(size_t region_bytes) {
    region_bytes_ = region_bytes;
    page_count_ = (region_bytes + kSvDeltaPageSize - 1u) / kSvDeltaPageSize;
    keyframe_index_ = 0ull;
    current_frame_ = 0ull;
    has_keyframe_ = false;
    shadow_mem_.assign(region_bytes_, uint8_t{0u});
    dirty_pages_.assign(page_count_, uint8_t{0u});
    history_.clear();
}

std::vector<uint8_t> VjSavestateDeltaCompress::encode_xor_rle(
    std::span<const uint8_t> prev,
    std::span<const uint8_t> curr
) {
    std::vector<uint8_t> out;
    const size_t n = std::min<size_t>(prev.size(), curr.size());
    size_t i = 0u;

    while (i < n) {
        // Count consecutive zero XOR bytes
        size_t zrun = 0u;
        while (i + zrun < n && (prev[i + zrun] ^ curr[i + zrun]) == 0u && zrun < 65535u) {
            ++zrun;
        }
        if (zrun > 0u) {
            if (zrun <= 127u) {
                out.push_back(static_cast<uint8_t>(0x7Fu + zrun));
            } else {
                out.push_back(0xFFu);
                out.push_back(static_cast<uint8_t>(zrun & 0xFFu));
                out.push_back(static_cast<uint8_t>((zrun >> 8u) & 0xFFu));
            }
            i += zrun;
            continue;
        }

        // Literal non-zero run (1..128 bytes)
        size_t lrun = 0u;
        while (i + lrun < n && (prev[i + lrun] ^ curr[i + lrun]) != 0u && lrun < 128u) {
            ++lrun;
        }
        out.push_back(static_cast<uint8_t>(lrun - 1u));
        for (size_t k = 0u; k < lrun; ++k) {
            out.push_back(static_cast<uint8_t>(prev[i + k] ^ curr[i + k]));
        }
        i += lrun;
    }

    return out;
}

bool VjSavestateDeltaCompress::apply_xor_rle_inplace(
    std::span<uint8_t> target,
    std::span<const uint8_t> xor_rle
) noexcept {
    size_t dst_pos = 0u;
    size_t src_pos = 0u;

    while (src_pos < xor_rle.size()) {
        const uint8_t ctrl = xor_rle[src_pos++];
        if (ctrl == 0xFFu) {
            if (src_pos + 2u > xor_rle.size()) return false;
            const size_t zrun = static_cast<size_t>(xor_rle[src_pos]) |
                                (static_cast<size_t>(xor_rle[src_pos + 1u]) << 8u);
            src_pos += 2u;
            if (dst_pos + zrun > target.size()) return false;
            dst_pos += zrun;
        } else if (ctrl >= 0x80u) {
            const size_t zrun = static_cast<size_t>(ctrl - 0x7Fu);
            if (dst_pos + zrun > target.size()) return false;
            dst_pos += zrun;
        } else {
            const size_t lrun = static_cast<size_t>(ctrl) + 1u;
            if (src_pos + lrun > xor_rle.size() || dst_pos + lrun > target.size()) {
                return false;
            }
            for (size_t k = 0u; k < lrun; ++k) {
                target[dst_pos + k] = static_cast<uint8_t>(target[dst_pos + k] ^ xor_rle[src_pos + k]);
            }
            src_pos += lrun;
            dst_pos += lrun;
        }
    }
    return dst_pos == target.size();
}

void VjSavestateDeltaCompress::mark_dirty_range(size_t offset, size_t len) noexcept {
    if (len == 0u || offset >= region_bytes_) {
        return;
    }
    const size_t end = std::min<size_t>(region_bytes_, offset + len);
    const size_t p0 = offset / kSvDeltaPageSize;
    const size_t p1 = (end - 1u) / kSvDeltaPageSize;
    for (size_t p = p0; p <= p1 && p < page_count_; ++p) {
        dirty_pages_[p] = uint8_t{1u};
    }
}

void VjSavestateDeltaCompress::mark_all_dirty() noexcept {
    std::fill(dirty_pages_.begin(), dirty_pages_.end(), uint8_t{1u});
}

void VjSavestateDeltaCompress::clear_dirty_flags() noexcept {
    std::fill(dirty_pages_.begin(), dirty_pages_.end(), uint8_t{0u});
}

size_t VjSavestateDeltaCompress::dirty_page_count() const noexcept {
    size_t c = 0u;
    for (uint8_t f : dirty_pages_) {
        if (f != 0u) ++c;
    }
    return c;
}

bool VjSavestateDeltaCompress::capture_keyframe(uint64_t frame_index, std::span<const uint8_t> full_mem) {
    if (full_mem.size() != region_bytes_) {
        reset(full_mem.size());
    }
    if (region_bytes_ == 0u) {
        return false;
    }
    std::memcpy(shadow_mem_.data(), full_mem.data(), region_bytes_);
    clear_dirty_flags();
    history_.clear();
    keyframe_index_ = frame_index;
    current_frame_ = frame_index;
    has_keyframe_ = true;
    return true;
}

bool VjSavestateDeltaCompress::capture_delta(
    uint64_t frame_index,
    std::span<const uint8_t> curr_mem,
    bool scan_all_pages
) {
    if (!has_keyframe_ || curr_mem.size() != region_bytes_) {
        return false;
    }

    SvDeltaFrameSnapshot snap{};
    snap.frame_index = frame_index;

    for (size_t p = 0u; p < page_count_; ++p) {
        if (!scan_all_pages && dirty_pages_[p] == 0u) {
            continue;
        }
        const size_t off = p * kSvDeltaPageSize;
        const size_t plen = std::min<size_t>(kSvDeltaPageSize, region_bytes_ - off);
        const auto prev_span = std::span<const uint8_t>(shadow_mem_.data() + off, plen);
        const auto curr_span = curr_mem.subspan(off, plen);

        if (std::memcmp(prev_span.data(), curr_span.data(), plen) == 0) {
            continue;
        }

        auto encoded = encode_xor_rle(prev_span, curr_span);
        snap.dirty_pages += 1u;
        snap.raw_dirty_bytes += plen;
        snap.compressed_bytes += encoded.size();
        snap.patches.push_back(SvDeltaPagePatch{static_cast<uint32_t>(p), std::move(encoded)});
        std::memcpy(shadow_mem_.data() + off, curr_span.data(), plen);
    }

    clear_dirty_flags();
    current_frame_ = frame_index;
    history_.push_back(std::move(snap));
    return true;
}

bool VjSavestateDeltaCompress::rewind_one_step(
    std::span<uint8_t> live_mem,
    uint64_t* out_restored_frame
) {
    if (!has_keyframe_ || history_.empty() || live_mem.size() != region_bytes_) {
        return false;
    }

    const auto& top = history_.back();
    for (const auto& patch : top.patches) {
        const size_t off = static_cast<size_t>(patch.page_index) * kSvDeltaPageSize;
        const size_t plen = std::min<size_t>(kSvDeltaPageSize, region_bytes_ - off);
        if (!apply_xor_rle_inplace(live_mem.subspan(off, plen), patch.xor_rle_bytes)) {
            return false;
        }
        std::memcpy(shadow_mem_.data() + off, live_mem.data() + off, plen);
    }

    history_.pop_back();
    current_frame_ = history_.empty() ? keyframe_index_ : history_.back().frame_index;
    clear_dirty_flags();
    if (out_restored_frame != nullptr) {
        *out_restored_frame = current_frame_;
    }
    return true;
}

bool VjSavestateDeltaCompress::rewind_to_frame(uint64_t target_frame, std::span<uint8_t> live_mem) {
    if (!has_keyframe_ || live_mem.size() != region_bytes_) {
        return false;
    }
    if (target_frame == current_frame_) {
        return true;
    }
    while (!history_.empty() && current_frame_ > target_frame) {
        if (!rewind_one_step(live_mem)) {
            return false;
        }
    }
    return current_frame_ == target_frame;
}

SvDeltaStats VjSavestateDeltaCompress::stats() const noexcept {
    SvDeltaStats s{};
    s.region_bytes = region_bytes_;
    s.page_count = page_count_;
    s.snapshot_count = history_.size();
    for (const auto& h : history_) {
        s.total_compressed_bytes += h.compressed_bytes;
    }
    if (!history_.empty() && region_bytes_ > 0u) {
        s.avg_compression_ratio = static_cast<double>(s.total_compressed_bytes) /
                                  (static_cast<double>(history_.size()) * static_cast<double>(region_bytes_));
    }
    return s;
}

} // namespace vj::runtime
