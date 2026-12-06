#include "vj_h4m_player.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace vj::media {

namespace {

constexpr uint8_t kFilmNavyR  = 0x1Bu;
constexpr uint8_t kFilmNavyG  = 0x20u;
constexpr uint8_t kFilmNavyB  = 0x36u;
constexpr uint8_t kSprocketR  = 0x38u;
constexpr uint8_t kSprocketG  = 0x3Eu;
constexpr uint8_t kSprocketB  = 0x5Au;

uint32_t fnv1a_32(std::span<const uint8_t> data) noexcept {
    uint32_t h = 2166136261u;
    for (uint8_t b : data) {
        h ^= b;
        h *= 16777619u;
    }
    return h;
}

void synthesize_deterministic_preview_frame(
    const Hvqm4SeqObj& seq,
    uint16_t chunk_format,
    uint32_t frame_index,
    std::span<const uint8_t> payload,
    std::vector<uint8_t>& out_rgba8
) {
    const uint32_t w = seq.width;
    const uint32_t h = seq.height;
    out_rgba8.resize(seq.frame_buffer_bytes_rgba8());
    const uint32_t sig = fnv1a_32(payload) ^ (frame_index * 2654435761u);

    // Distinct non-black tint by frame type (I-frame crimson, P-frame gold, B-frame cyan)
    uint8_t base_r = 48u;
    uint8_t base_g = 96u;
    uint8_t base_b = 160u;
    if (chunk_format == kH4mVideoIFrame) {
        base_r = 210u; base_g = 42u; base_b = 34u;
    } else if (chunk_format == kH4mVideoPFrame) {
        base_r = 228u; base_g = 182u; base_b = 36u;
    } else if (chunk_format == kH4mVideoBFrame) {
        base_r = 56u; base_g = 188u; base_b = 232u;
    }

    const uint8_t mod_r = static_cast<uint8_t>(sig & 0x1Fu);
    const uint8_t mod_g = static_cast<uint8_t>((sig >> 8u) & 0x1Fu);
    const uint8_t mod_b = static_cast<uint8_t>((sig >> 16u) & 0x1Fu);

    for (uint32_t y = 0u; y < h; ++y) {
        const uint8_t gy = static_cast<uint8_t>((y * 32u) / (std::max)(1u, h));
        for (uint32_t x = 0u; x < w; ++x) {
            const size_t idx = (static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)) * 4u;
            const uint8_t gx = static_cast<uint8_t>((x * 32u) / (std::max)(1u, w));
            out_rgba8[idx + 0u] = static_cast<uint8_t>(std::clamp<int>(base_r - 16 + mod_r / 2 + gx / 2, 16, 255));
            out_rgba8[idx + 1u] = static_cast<uint8_t>(std::clamp<int>(base_g - 16 + mod_g / 2 + gy / 2, 16, 255));
            out_rgba8[idx + 2u] = static_cast<uint8_t>(std::clamp<int>(base_b - 16 + mod_b / 2, 16, 255));
            out_rgba8[idx + 3u] = 255u;
        }
    }
}

std::vector<int16_t> decode_pcm16_be_chunk(std::span<const uint8_t> payload, uint8_t channels) {
    std::vector<int16_t> out;
    if (channels == 0u || channels > 2u || payload.size() < 2u) {
        return out;
    }
    const size_t total_samples = payload.size() / 2u;
    if (channels == 1u) {
        out.reserve(total_samples * 2u);
        for (size_t i = 0u; i < total_samples; ++i) {
            const int16_t s = static_cast<int16_t>(h4m_be16(payload, i * 2u));
            out.push_back(s);
            out.push_back(s);
        }
    } else {
        const size_t stereo_frames = total_samples / 2u;
        out.reserve(stereo_frames * 2u);
        for (size_t i = 0u; i < stereo_frames * 2u; ++i) {
            out.push_back(static_cast<int16_t>(h4m_be16(payload, i * 2u)));
        }
    }
    return out;
}

void init_seq_from_header(const H4mHeader& h, Hvqm4SeqObj& seq) noexcept {
    seq.initialized       = true;
    seq.width             = h.width;
    seq.height            = h.height;
    seq.h_sampling_rate   = h.h_sampling_rate;
    seq.v_sampling_rate   = h.v_sampling_rate;
    seq.usec_per_frame    = (h.usec_per_frame > 0u) ? h.usec_per_frame : 33367u;
    seq.gop_count         = h.gop_count;
    seq.video_frame_total = h.video_frame_total;
    seq.audio_frame_total = h.audio_frame_total;
    seq.audio_channels    = h.audio_channels;
    seq.audio_format      = h.audio_format;
    seq.audio_sample_rate = (h.audio_sample_rate > 0u) ? h.audio_sample_rate : 32000u;
}

} // namespace

H4mCompositeRect compute_h4m_pillarbox_rect(
    uint32_t out_w,
    uint32_t out_h,
    float content_aspect
) noexcept {
    H4mCompositeRect r{};
    if (out_w == 0u || out_h == 0u) {
        return r;
    }
    const float safe_aspect = (content_aspect >= 0.5f && content_aspect <= 4.0f) ? content_aspect : (4.0f / 3.0f);
    const float win_aspect  = static_cast<float>(out_w) / static_cast<float>(out_h);

    if (win_aspect > safe_aspect + 0.005f) {
        uint32_t cw = (std::min)(out_w, static_cast<uint32_t>(std::floor(static_cast<float>(out_h) * safe_aspect + 0.5f)));
        // Snap horizontal width and left bar boundary to even pixel counts (8-byte RGBA8 / 4:2:2 YUV alignment)
        // so odd output resolutions never split chroma pairs or bleed across mask edges.
        if (out_w >= 4u && cw >= 2u) {
            cw &= ~1u;
        }
        uint32_t pad_l = (out_w - cw) / 2u;
        if (out_w >= 4u) {
            pad_l &= ~1u;
        }
        if (pad_l + cw > out_w) {
            cw = (out_w - pad_l) & ~1u;
        }
        const uint32_t pad_r = out_w - pad_l - cw;
        r.content_x   = pad_l;
        r.content_y   = 0u;
        r.content_w   = cw;
        r.content_h   = out_h;
        r.left_bar_w  = pad_l;
        r.right_bar_x = pad_l + cw;
        r.right_bar_w = pad_r;
        r.has_masks   = (pad_l > 0u || pad_r > 0u);
    } else if (win_aspect < safe_aspect - 0.005f) {
        uint32_t ch = (std::min)(out_h, static_cast<uint32_t>(std::floor(static_cast<float>(out_w) / safe_aspect + 0.5f)));
        if (out_h >= 4u && ch >= 2u) {
            ch &= ~1u;
        }
        uint32_t pad_t = (out_h - ch) / 2u;
        if (out_h >= 4u) {
            pad_t &= ~1u;
        }
        r.content_x   = 0u;
        r.content_y   = pad_t;
        r.content_w   = out_w;
        r.content_h   = ch;
        r.has_masks   = false;
    } else {
        r.content_x   = 0u;
        r.content_y   = 0u;
        r.content_w   = out_w;
        r.content_h   = out_h;
        r.has_masks   = false;
    }
    return r;
}

bool H4mPlayer::open(std::span<const uint8_t> h4m_stream) {
    close();
    auto demuxed = demux_h4m_stream(h4m_stream);
    if (!demuxed.has_value()) {
        return false;
    }
    const H4mHeader& h = demuxed->header;
    if (h.width == 0u || h.height == 0u) {
        return false;
    }

    raw_stream_.assign(h4m_stream.begin(), h4m_stream.end());
    demux_          = std::move(*demuxed);
    streaming_mode_ = false;
    stream_parse_offset_ = raw_stream_.size();
    init_seq_from_header(h, seq_);

    frame_rgba8_.assign(seq_.frame_buffer_bytes_rgba8(), 0u);
    reset_playback();
    return true;
}

bool H4mPlayer::open_streaming_header(std::span<const uint8_t> header_bytes) {
    close();
    auto hdr = parse_h4m_header_prefix(header_bytes);
    if (!hdr.has_value() || hdr->width == 0u || hdr->height == 0u) {
        return false;
    }
    if (header_bytes.size() < hdr->header_size) {
        return false;
    }

    raw_stream_.assign(header_bytes.begin(), header_bytes.end());
    demux_ = H4mDemuxResult{};
    demux_.header = *hdr;
    streaming_mode_      = true;
    stream_parse_offset_ = hdr->header_size;
    init_seq_from_header(*hdr, seq_);

    frame_rgba8_.assign(seq_.frame_buffer_bytes_rgba8(), 0u);
    reset_playback();
    eof_ = (seq_.gop_count == 0u);

    // Parse any complete GOPs already included in the initial buffer
    (void)feed_stream_bytes({});
    return true;
}

size_t H4mPlayer::feed_stream_bytes(std::span<const uint8_t> chunk_bytes) {
    if (!seq_.initialized || !streaming_mode_) {
        return 0u;
    }
    if (!chunk_bytes.empty()) {
        raw_stream_.insert(raw_stream_.end(), chunk_bytes.begin(), chunk_bytes.end());
    }

    size_t gops_parsed_now = 0u;
    while (demux_.gops.size() < seq_.gop_count) {
        H4mGopDesc gd{};
        size_t next_off = stream_parse_offset_;
        const uint32_t gop_idx = static_cast<uint32_t>(demux_.gops.size());
        const int st = parse_h4m_gop_at(raw_stream_, stream_parse_offset_, gop_idx, gd, demux_.chunks, next_off);
        if (st != 1) {
            break;
        }
        demux_.video_chunk_count += gd.video_frames;
        demux_.audio_chunk_count += gd.audio_frames;
        demux_.gops.push_back(gd);
        stream_parse_offset_ = next_off;
        ++gops_parsed_now;
    }
    demux_.parsed_end_offset = static_cast<uint32_t>(stream_parse_offset_);
    if (!skipped_) {
        eof_ = (demux_.gops.size() >= seq_.gop_count) && (chunk_cursor_ >= demux_.chunks.size());
    }
    return gops_parsed_now;
}

void H4mPlayer::close() {
    seq_ = Hvqm4SeqObj{};
    demux_ = H4mDemuxResult{};
    raw_stream_.clear();
    frame_rgba8_.clear();
    streaming_mode_            = false;
    skipped_                   = false;
    stream_parse_offset_       = 0u;
    chunk_cursor_              = 0u;
    current_gop_index_         = 0u;
    video_frames_decoded_      = 0u;
    video_pts_usec_            = 0ull;
    audio_pts_usec_            = 0ull;
    last_target_usec_          = 0ull;
    clock_offset_usec_         = 0ull;
    drift_clamp_count_         = 0ull;
    total_audio_stereo_frames_ = 0ull;
    eof_                       = false;
}

void H4mPlayer::reset_playback() noexcept {
    skipped_                   = false;
    chunk_cursor_              = 0u;
    current_gop_index_         = 0u;
    video_frames_decoded_      = 0u;
    video_pts_usec_            = 0ull;
    audio_pts_usec_            = 0ull;
    last_target_usec_          = 0ull;
    clock_offset_usec_         = 0ull;
    drift_clamp_count_         = 0ull;
    total_audio_stereo_frames_ = 0ull;
    eof_                       = streaming_mode_ ? (seq_.gop_count == 0u) : demux_.chunks.empty();
}

void H4mPlayer::skip_and_reset(bool clear_framebuffer) noexcept {
    skipped_                   = true;
    eof_                       = true;
    chunk_cursor_              = demux_.chunks.size();
    current_gop_index_         = seq_.gop_count;
    video_frames_decoded_      = 0u;
    video_pts_usec_            = 0ull;
    audio_pts_usec_            = 0ull;
    last_target_usec_          = 0ull;
    clock_offset_usec_         = 0ull;
    total_audio_stereo_frames_ = 0ull;
    if (clear_framebuffer && !frame_rgba8_.empty()) {
        for (size_t i = 0u; i + 3u < frame_rgba8_.size(); i += 4u) {
            frame_rgba8_[i + 0u] = 0u;
            frame_rgba8_[i + 1u] = 0u;
            frame_rgba8_[i + 2u] = 0u;
            frame_rgba8_[i + 3u] = 255u;
        }
    }
}

bool H4mPlayer::decode_video_chunk(const H4mChunkDesc& chunk) {
    if (!h4m_in_bounds(raw_stream_.size(), chunk.payload_offset, chunk.payload_size)) {
        return false;
    }
    const std::span<const uint8_t> payload(raw_stream_.data() + chunk.payload_offset, chunk.payload_size);
    if (video_hook_) {
        if (video_hook_(seq_, chunk.chunk_format, video_frames_decoded_, payload, frame_rgba8_)) {
            return true;
        }
    }
    synthesize_deterministic_preview_frame(seq_, chunk.chunk_format, video_frames_decoded_, payload, frame_rgba8_);
    return true;
}

uint32_t H4mPlayer::decode_audio_chunk(const H4mChunkDesc& chunk, std::vector<int16_t>& out_stereo_pcm) {
    if (seq_.audio_channels == 0u ||
        !h4m_in_bounds(raw_stream_.size(), chunk.payload_offset, chunk.payload_size)) {
        return 0u;
    }
    const std::span<const uint8_t> payload(raw_stream_.data() + chunk.payload_offset, chunk.payload_size);
    std::vector<int16_t> pcm;
    if (seq_.audio_format == kH4mAudioImaAdpcm) {
        pcm = decode_h4m_ima_audio_chunk(payload, seq_.audio_channels);
    } else if (seq_.audio_format == kH4mAudioPcm16) {
        pcm = decode_pcm16_be_chunk(payload, seq_.audio_channels);
    }
    const uint32_t stereo_frames = static_cast<uint32_t>(pcm.size() / 2u);
    out_stereo_pcm.insert(out_stereo_pcm.end(), pcm.begin(), pcm.end());
    total_audio_stereo_frames_ += static_cast<uint64_t>(stereo_frames);
    audio_pts_usec_ = (total_audio_stereo_frames_ * 1000000ull) / static_cast<uint64_t>(seq_.audio_sample_rate);
    return stereo_frames;
}

H4mPlaybackTickResult H4mPlayer::step_to_time_usec(
    uint64_t target_usec,
    std::vector<int16_t>& out_stereo_pcm
) {
    H4mPlaybackTickResult res{};
    if (!seq_.initialized || skipped_) {
        res.eof_reached = true;
        return res;
    }

    // Clamp sudden wall-clock stalls (> 250 ms jump) so long movies never burst-skip multiple GOPs.
    uint64_t effective_target = target_usec;
    if (video_frames_decoded_ > 0u && target_usec > last_target_usec_) {
        const uint64_t delta = target_usec - last_target_usec_;
        if (delta > static_cast<uint64_t>(kMaxStepCatchupUsec)) {
            clock_offset_usec_ += (delta - static_cast<uint64_t>(kMaxStepCatchupUsec));
            res.drift_clamped = true;
            ++drift_clamp_count_;
        }
    }
    last_target_usec_ = target_usec;
    effective_target  = (target_usec > clock_offset_usec_) ? (target_usec - clock_offset_usec_) : 0ull;

    const bool has_audio_track = (seq_.audio_channels > 0u && seq_.audio_frame_total > 0u);
    while (chunk_cursor_ < demux_.chunks.size()) {
        const H4mChunkDesc& chunk = demux_.chunks[chunk_cursor_];
        current_gop_index_ = chunk.gop_index;
        if (chunk.chunk_type == kH4mChunkAudio) {
            // Keep audio fed slightly ahead of or aligned with effective_target
            if (audio_pts_usec_ > effective_target + static_cast<uint64_t>(seq_.usec_per_frame)) {
                break;
            }
            res.audio_stereo_frames_decoded += decode_audio_chunk(chunk, out_stereo_pcm);
            ++chunk_cursor_;
            continue;
        }
        if (chunk.chunk_type == kH4mChunkVideo) {
            const uint64_t next_vpts = static_cast<uint64_t>(video_frames_decoded_ + 1u) * static_cast<uint64_t>(seq_.usec_per_frame);
            if (video_frames_decoded_ > 0u && next_vpts > effective_target) {
                break;
            }
            // If video is ahead of audio beyond kMaxAvDriftUsec, clamp/hold video until audio catches up
            if (has_audio_track && total_audio_stereo_frames_ > 0ull) {
                const int64_t projected_drift = static_cast<int64_t>(next_vpts) - static_cast<int64_t>(audio_pts_usec_);
                if (projected_drift > kMaxAvDriftUsec) {
                    res.drift_clamped = true;
                    ++drift_clamp_count_;
                    break;
                }
            }
            if (decode_video_chunk(chunk)) {
                video_frames_decoded_ += 1u;
                video_pts_usec_ = static_cast<uint64_t>(video_frames_decoded_) * static_cast<uint64_t>(seq_.usec_per_frame);
                res.video_frame_updated = true;
                res.video_chunk_format  = chunk.chunk_format;
            }
            ++chunk_cursor_;
            continue;
        }
        ++chunk_cursor_;
    }

    const bool all_gops_parsed = !streaming_mode_ || (demux_.gops.size() >= seq_.gop_count);
    eof_ = all_gops_parsed && (chunk_cursor_ >= demux_.chunks.size());

    res.video_frame_index = video_frames_decoded_;
    res.current_gop_index = current_gop_index_;
    res.video_pts_usec    = video_pts_usec_;
    res.audio_pts_usec    = audio_pts_usec_;
    res.av_drift_usec     = static_cast<int64_t>(video_pts_usec_) - static_cast<int64_t>(audio_pts_usec_);
    res.eof_reached       = eof_;
    return res;
}

H4mCompositeRect H4mPlayer::composite_masked_rgba8(
    uint32_t out_w,
    uint32_t out_h,
    std::vector<uint8_t>& out_rgba8,
    H4mMaskStyle mask_style
) const {
    const H4mCompositeRect rect = compute_h4m_pillarbox_rect(out_w, out_h, 4.0f / 3.0f);
    if (out_w == 0u || out_h == 0u) {
        out_rgba8.clear();
        return rect;
    }

    out_rgba8.assign(static_cast<size_t>(out_w) * static_cast<size_t>(out_h) * 4u, 0u);

    // 1. Fill pillarbox mask bars (SolidBlack or CinemaFilmStrip), strictly keeping sprockets inside bars
    for (uint32_t y = 0u; y < out_h; ++y) {
        const bool sprocket_row = ((y % 16u) >= 4u && (y % 16u) < 12u);
        for (uint32_t x = 0u; x < out_w; ++x) {
            const size_t dst = (static_cast<size_t>(y) * static_cast<size_t>(out_w) + static_cast<size_t>(x)) * 4u;
            if (mask_style == H4mMaskStyle::CinemaFilmStrip) {
                const bool in_left_sprocket =
                    (rect.left_bar_w >= 16u && x >= 4u && x < 12u && x < rect.left_bar_w && sprocket_row);
                const bool in_right_sprocket =
                    (rect.right_bar_w >= 16u && x >= out_w - 12u && x < out_w - 4u && x >= rect.right_bar_x && sprocket_row);
                if (in_left_sprocket || in_right_sprocket) {
                    out_rgba8[dst + 0u] = kSprocketR;
                    out_rgba8[dst + 1u] = kSprocketG;
                    out_rgba8[dst + 2u] = kSprocketB;
                } else {
                    out_rgba8[dst + 0u] = kFilmNavyR;
                    out_rgba8[dst + 1u] = kFilmNavyG;
                    out_rgba8[dst + 2u] = kFilmNavyB;
                }
            } else {
                out_rgba8[dst + 0u] = 0u;
                out_rgba8[dst + 1u] = 0u;
                out_rgba8[dst + 2u] = 0u;
            }
            out_rgba8[dst + 3u] = 255u;
        }
    }

    // 2. Blit 4:3 decoded video strictly inside [content_x, content_x + content_w) x [content_y, content_y + content_h)
    if (!seq_.initialized || frame_rgba8_.size() < seq_.frame_buffer_bytes_rgba8() ||
        rect.content_w == 0u || rect.content_h == 0u) {
        return rect;
    }

    const uint32_t src_w = seq_.width;
    const uint32_t src_h = seq_.height;
    const uint32_t max_dy = (std::min)(rect.content_h, out_h - rect.content_y);
    const uint32_t max_dx = (std::min)(rect.content_w, out_w - rect.content_x);

    for (uint32_t dy = 0u; dy < max_dy; ++dy) {
        const uint32_t sy = (std::min)(
            src_h - 1u,
            static_cast<uint32_t>((static_cast<uint64_t>(dy) * static_cast<uint64_t>(src_h)) / static_cast<uint64_t>(rect.content_h)));
        for (uint32_t dx = 0u; dx < max_dx; ++dx) {
            const uint32_t sx = (std::min)(
                src_w - 1u,
                static_cast<uint32_t>((static_cast<uint64_t>(dx) * static_cast<uint64_t>(src_w)) / static_cast<uint64_t>(rect.content_w)));
            const size_t src_i = (static_cast<size_t>(sy) * static_cast<size_t>(src_w) + static_cast<size_t>(sx)) * 4u;
            const size_t dst_i = (static_cast<size_t>(rect.content_y + dy) * static_cast<size_t>(out_w) +
                                  static_cast<size_t>(rect.content_x + dx)) * 4u;
            out_rgba8[dst_i + 0u] = frame_rgba8_[src_i + 0u];
            out_rgba8[dst_i + 1u] = frame_rgba8_[src_i + 1u];
            out_rgba8[dst_i + 2u] = frame_rgba8_[src_i + 2u];
            out_rgba8[dst_i + 3u] = frame_rgba8_[src_i + 3u];
        }
    }

    return rect;
}

} // namespace vj::media
