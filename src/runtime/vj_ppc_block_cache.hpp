#pragma once

// ============================================================================
// Viewtiful Joe WinPort — PowerPC Gekko Basic-Block Pre-Decoder, Hash/LRU Cache
// & Liveness (GPR/FPR/CR) Analyzer (standalone C++20, zero external deps)
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <functional>
#include <list>
#include <optional>
#include <unordered_map>
#include <vector>

namespace vj::runtime {

enum class PredecodedOpKind : uint8_t {
    Unknown = 0u,
    Integer,
    Load,
    Store,
    BranchDirect,
    BranchConditional,
    BranchIndirect,
    Spr,
    System,
    Float,
    PairedSingles
};

struct PredecodedInsn {
    uint32_t         pc               = 0u;
    uint32_t         raw_word         = 0u;
    uint8_t          primary_op       = 0u;
    uint16_t         extended_op      = 0u;
    PredecodedOpKind kind             = PredecodedOpKind::Unknown;
    uint32_t         gpr_read_mask    = 0u;
    uint32_t         gpr_write_mask   = 0u;
    uint32_t         fpr_read_mask    = 0u;
    uint32_t         fpr_write_mask   = 0u;
    uint8_t          cr_read_mask     = 0u;
    uint8_t          cr_write_mask    = 0u;
    bool             reads_lr         = false;
    bool             writes_lr        = false;
    bool             reads_ctr        = false;
    bool             writes_ctr       = false;
    bool             reads_memory     = false;
    bool             writes_memory    = false;
    bool             terminates_block = false;
    std::optional<uint32_t> branch_target;
};

struct DecodedBasicBlock {
    uint32_t                    start_pc          = 0u;
    uint32_t                    end_pc            = 0u; // exclusive (start_pc + insns.size() * 4)
    std::vector<PredecodedInsn> insns;
    uint32_t                    gpr_read_mask     = 0u;
    uint32_t                    gpr_write_mask    = 0u;
    uint32_t                    live_in_gpr_mask  = 0u;
    uint32_t                    fpr_read_mask     = 0u;
    uint32_t                    fpr_write_mask    = 0u;
    uint32_t                    live_in_fpr_mask  = 0u;
    uint8_t                     cr_read_mask      = 0u;
    uint8_t                     cr_write_mask     = 0u;
    uint8_t                     live_in_cr_mask   = 0u;
    bool                        reads_lr          = false;
    bool                        writes_lr         = false;
    bool                        reads_ctr         = false;
    bool                        writes_ctr        = false;
    bool                        reads_memory      = false;
    bool                        writes_memory     = false;
    bool                        ended_by_branch   = false;
    bool                        truncated_by_cap  = false;
    uint64_t                    generation        = 0u;
};

struct BlockCacheStats {
    uint64_t hits                = 0u;
    uint64_t misses              = 0u;
    uint64_t evictions           = 0u;
    uint64_t invalidations       = 0u;
    uint64_t range_invalidations = 0u;
    uint64_t blocks_decoded      = 0u;
    size_t   cached_blocks       = 0u;
    size_t   capacity            = 0u;
};

class VjPpcBlockCache {
public:
    static constexpr size_t   kDefaultCapacity      = 2048u;
    static constexpr uint32_t kDefaultMaxBlockInsns = 64u;

    using ReadWordFn = std::function<bool(uint32_t vaddr, uint32_t& out_word)>;

    explicit VjPpcBlockCache(
        size_t max_blocks = kDefaultCapacity,
        uint32_t max_block_insns = kDefaultMaxBlockInsns
    );

    [[nodiscard]] static PredecodedInsn predecode_insn(uint32_t pc, uint32_t word) noexcept;

    // Looks up or decodes the basic block starting at `start_pc`. Returns nullptr if `start_pc` is
    // unaligned or unreadable. Returned pointer remains valid until the next mutating cache call.
    [[nodiscard]] const DecodedBasicBlock* get_or_decode(uint32_t start_pc, const ReadWordFn& read_word);

    // Fast-path lookup without decoding on miss (updates LRU order and hit/miss counters).
    [[nodiscard]] const DecodedBasicBlock* find_cached(uint32_t start_pc) noexcept;

    // Invalidates all cached blocks overlapping [addr, addr + byte_len). Returns evicted block count.
    size_t invalidate_range(uint32_t addr, uint32_t byte_len) noexcept;

    // Clears all cached blocks.
    void invalidate_all() noexcept;

    [[nodiscard]] BlockCacheStats stats() const noexcept;
    void reset_stats() noexcept;

    [[nodiscard]] size_t size() const noexcept { return map_.size(); }
    [[nodiscard]] size_t capacity() const noexcept { return max_blocks_; }
    [[nodiscard]] uint32_t max_block_insns() const noexcept { return max_block_insns_; }

private:
    struct CacheEntry {
        uint32_t          start_pc = 0u;
        DecodedBasicBlock block;
    };

    using LruList = std::list<CacheEntry>;

    DecodedBasicBlock decode_block_uncached(uint32_t start_pc, const ReadWordFn& read_word) const;

    size_t   max_blocks_      = kDefaultCapacity;
    uint32_t max_block_insns_ = kDefaultMaxBlockInsns;
    uint64_t generation_      = 1u;

    LruList                                     lru_;
    std::unordered_map<uint32_t, LruList::iterator> map_;
    BlockCacheStats                             stats_{};
};

} // namespace vj::runtime
