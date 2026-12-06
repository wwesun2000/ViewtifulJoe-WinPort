#include "vj_decomp_entity_pool.hpp"

namespace vj::decompiled {

VjDecompEntityPool::VjDecompEntityPool() noexcept {
    reset();
}

void VjDecompEntityPool::reset() noexcept {
    for (auto& slot : slots_) {
        slot.generation = 1u;
        slot.occupied   = false;
        slot.data       = {};
    }
    bucket_counts_.fill(0u);
    live_count_          = 0u;
    total_spawns_        = 0ull;
    total_destroys_      = 0ull;
    spawn_rejections_    = 0ull;
    stale_handle_checks_ = 0ull;
}

EntPoolHandle VjDecompEntityPool::spawn(
    EntPoolBucket bucket,
    uint32_t archetype_id,
    float pos_x,
    float pos_y,
    float hp
) noexcept {
    const size_t bidx = static_cast<size_t>(bucket);
    if (bidx >= kEntPoolBucketCount || live_count_ >= kCapacity) {
        spawn_rejections_ += 1ull;
        return EntPoolHandle{};
    }

    for (size_t i = 0u; i < kCapacity; ++i) {
        if (!slots_[i].occupied) {
            Slot& s = slots_[i];
            if (s.generation == 0u) {
                s.generation = 1u;
            }
            s.occupied          = true;
            s.data              = {};
            s.data.bucket       = bucket;
            s.data.archetype_id = archetype_id;
            s.data.pos_x        = pos_x;
            s.data.pos_y        = pos_y;
            s.data.hp           = hp;

            live_count_         += 1u;
            bucket_counts_[bidx] += 1u;
            total_spawns_       += 1ull;
            return EntPoolHandle{static_cast<uint16_t>(i), s.generation};
        }
    }

    spawn_rejections_ += 1ull;
    return EntPoolHandle{};
}

bool VjDecompEntityPool::destroy(EntPoolHandle handle) noexcept {
    if (!validate_handle_internal(handle)) {
        return false;
    }
    Slot& s = slots_[handle.slot_index];
    const size_t bidx = static_cast<size_t>(s.data.bucket);
    if (bidx < kEntPoolBucketCount && bucket_counts_[bidx] > 0u) {
        bucket_counts_[bidx] -= 1u;
    }
    s.occupied = false;
    s.generation = static_cast<uint16_t>(s.generation + 1u);
    if (s.generation == 0u) {
        s.generation = 1u;
    }
    s.data = {};
    if (live_count_ > 0u) {
        live_count_ -= 1u;
    }
    total_destroys_ += 1ull;
    return true;
}

bool VjDecompEntityPool::is_alive(EntPoolHandle handle) const noexcept {
    return validate_handle_internal(handle);
}

EntPoolActorData* VjDecompEntityPool::get(EntPoolHandle handle) noexcept {
    if (!validate_handle_internal(handle)) {
        return nullptr;
    }
    return &slots_[handle.slot_index].data;
}

const EntPoolActorData* VjDecompEntityPool::get(EntPoolHandle handle) const noexcept {
    if (!validate_handle_internal(handle)) {
        return nullptr;
    }
    return &slots_[handle.slot_index].data;
}

size_t VjDecompEntityPool::for_each_by_priority(
    const std::function<void(EntPoolHandle, EntPoolActorData&)>& visitor
) {
    if (!visitor) {
        return 0u;
    }
    size_t visited = 0u;
    for (uint8_t b = 0u; b < static_cast<uint8_t>(kEntPoolBucketCount); ++b) {
        const auto target_bucket = static_cast<EntPoolBucket>(b);
        if (bucket_counts_[b] == 0u) {
            continue;
        }
        for (size_t i = 0u; i < kCapacity; ++i) {
            Slot& s = slots_[i];
            if (s.occupied && s.data.bucket == target_bucket) {
                const EntPoolHandle h{static_cast<uint16_t>(i), s.generation};
                visitor(h, s.data);
                visited += 1u;
            }
        }
    }
    return visited;
}

size_t VjDecompEntityPool::tick_all_ages() noexcept {
    size_t ticked = 0u;
    for (uint8_t b = 0u; b < static_cast<uint8_t>(kEntPoolBucketCount); ++b) {
        const auto target_bucket = static_cast<EntPoolBucket>(b);
        if (bucket_counts_[b] == 0u) {
            continue;
        }
        for (size_t i = 0u; i < kCapacity; ++i) {
            Slot& s = slots_[i];
            if (s.occupied && s.data.bucket == target_bucket) {
                s.data.age_frames += 1u;
                ticked += 1u;
            }
        }
    }
    return ticked;
}

size_t VjDecompEntityPool::count_in_bucket(EntPoolBucket bucket) const noexcept {
    const size_t bidx = static_cast<size_t>(bucket);
    return (bidx < kEntPoolBucketCount) ? bucket_counts_[bidx] : 0u;
}

EntPoolStats VjDecompEntityPool::stats() const noexcept {
    EntPoolStats st{};
    st.capacity            = kCapacity;
    st.live_count          = live_count_;
    st.free_count          = kCapacity - live_count_;
    st.total_spawns        = total_spawns_;
    st.total_destroys      = total_destroys_;
    st.spawn_rejections    = spawn_rejections_;
    st.stale_handle_checks = stale_handle_checks_;
    st.per_bucket_counts   = bucket_counts_;
    return st;
}

std::string_view VjDecompEntityPool::bucket_to_string(EntPoolBucket bucket) noexcept {
    switch (bucket) {
        case EntPoolBucket::Player:     return "Player";
        case EntPoolBucket::Enemy:      return "Enemy";
        case EntPoolBucket::Projectile: return "Projectile";
        case EntPoolBucket::Gimmick:    return "Gimmick";
        case EntPoolBucket::Particle:   return "Particle";
        default:                        return "Unknown";
    }
}

bool VjDecompEntityPool::validate_handle_internal(EntPoolHandle handle) const noexcept {
    if (handle.is_null() || handle.slot_index >= kCapacity) {
        stale_handle_checks_ += 1ull;
        return false;
    }
    const Slot& s = slots_[handle.slot_index];
    if (!s.occupied || s.generation != handle.generation) {
        stale_handle_checks_ += 1ull;
        return false;
    }
    return true;
}

} // namespace vj::decompiled
