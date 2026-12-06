#include "runtime/vj_os_exception_context.hpp"

#include <algorithm>
#include <bit>
#include <unordered_set>

namespace vj::runtime {

namespace {

void write_be16(uint8_t* p, uint16_t v) noexcept {
    p[0] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
    p[1] = static_cast<uint8_t>(v & 0xFFu);
}

void write_be32(uint8_t* p, uint32_t v) noexcept {
    p[0] = static_cast<uint8_t>((v >> 24u) & 0xFFu);
    p[1] = static_cast<uint8_t>((v >> 16u) & 0xFFu);
    p[2] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
    p[3] = static_cast<uint8_t>(v & 0xFFu);
}

void write_be64(uint8_t* p, uint64_t v) noexcept {
    for (int i = 0; i < 8; ++i) {
        p[i] = static_cast<uint8_t>((v >> ((7 - i) * 8)) & 0xFFull);
    }
}

[[nodiscard]] uint16_t read_be16(const uint8_t* p) noexcept {
    return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8u) | static_cast<uint16_t>(p[1]));
}

[[nodiscard]] uint32_t read_be32(const uint8_t* p) noexcept {
    return (static_cast<uint32_t>(p[0]) << 24u) |
           (static_cast<uint32_t>(p[1]) << 16u) |
           (static_cast<uint32_t>(p[2]) << 8u) |
           static_cast<uint32_t>(p[3]);
}

[[nodiscard]] uint64_t read_be64(const uint8_t* p) noexcept {
    uint64_t v = 0ull;
    for (int i = 0; i < 8; ++i) {
        v = (v << 8u) | static_cast<uint64_t>(p[i]);
    }
    return v;
}

} // namespace

void VjOsExceptionContext::reset() {
    for (auto& h : handlers_) {
        h = nullptr;
    }
    counts_.fill(0ull);
    total_dispatches_ = 0ull;
}

bool VjOsExceptionContext::save_os_context(
    const PPCContext& ctx,
    std::span<uint8_t> dst_be,
    OsExcMeta meta
) noexcept {
    if (dst_be.size() < kOsExcContextBytes) {
        return false;
    }
    std::fill(dst_be.begin(), dst_be.begin() + static_cast<std::ptrdiff_t>(kOsExcContextBytes), uint8_t{0u});
    uint8_t* base = dst_be.data();

    for (size_t i = 0u; i < 32u; ++i) {
        write_be32(base + i * 4u, ctx.r[i]);
    }
    write_be32(base + 0x080u, ctx.pack_cr());
    write_be32(base + 0x084u, ctx.lr);
    write_be32(base + 0x088u, ctx.ctr);
    write_be32(base + 0x08Cu, ctx.xer);

    for (size_t i = 0u; i < 32u; ++i) {
        write_be64(base + 0x090u + i * 8u, std::bit_cast<uint64_t>(ctx.f[i]));
    }
    write_be32(base + 0x190u, 0u);
    write_be32(base + 0x194u, ctx.fpscr);
    write_be32(base + 0x198u, ctx.srr0);
    write_be32(base + 0x19Cu, ctx.srr1);
    write_be16(base + 0x1A0u, meta.mode);
    write_be16(base + 0x1A2u, meta.state);

    for (size_t i = 0u; i < 8u; ++i) {
        write_be32(base + 0x1A4u + i * 4u, ctx.gqr[i]);
    }
    write_be32(base + 0x1C4u, 0u);

    for (size_t i = 0u; i < 32u; ++i) {
        write_be64(base + 0x1C8u + i * 8u, std::bit_cast<uint64_t>(static_cast<double>(ctx.ps1[i])));
    }
    return true;
}

bool VjOsExceptionContext::load_os_context(
    std::span<const uint8_t> src_be,
    PPCContext& ctx,
    OsExcMeta* out_meta
) noexcept {
    if (src_be.size() < kOsExcContextBytes) {
        return false;
    }
    const uint8_t* base = src_be.data();

    for (size_t i = 0u; i < 32u; ++i) {
        ctx.r[i] = read_be32(base + i * 4u);
    }
    ctx.unpack_cr(0xFFu, read_be32(base + 0x080u));
    ctx.lr = read_be32(base + 0x084u);
    ctx.ctr = read_be32(base + 0x088u);
    ctx.xer = read_be32(base + 0x08Cu);

    for (size_t i = 0u; i < 32u; ++i) {
        ctx.f[i] = std::bit_cast<double>(read_be64(base + 0x090u + i * 8u));
        ctx.ps0[i] = static_cast<float>(ctx.f[i]);
    }
    ctx.fpscr = read_be32(base + 0x194u);
    ctx.srr0 = read_be32(base + 0x198u);
    ctx.srr1 = read_be32(base + 0x19Cu);

    if (out_meta != nullptr) {
        out_meta->mode = read_be16(base + 0x1A0u);
        out_meta->state = read_be16(base + 0x1A2u);
    }

    for (size_t i = 0u; i < 8u; ++i) {
        ctx.gqr[i] = read_be32(base + 0x1A4u + i * 4u);
    }
    for (size_t i = 0u; i < 32u; ++i) {
        ctx.ps1[i] = static_cast<float>(std::bit_cast<double>(read_be64(base + 0x1C8u + i * 8u)));
    }
    return true;
}

bool VjOsExceptionContext::set_handler(OsExcVector vector_id, OsExcHandlerFn handler) {
    const size_t idx = static_cast<size_t>(vector_id);
    if (idx >= kOsExcVectorCount) {
        return false;
    }
    handlers_[idx] = std::move(handler);
    return true;
}

bool VjOsExceptionContext::clear_handler(OsExcVector vector_id) {
    const size_t idx = static_cast<size_t>(vector_id);
    if (idx >= kOsExcVectorCount) {
        return false;
    }
    handlers_[idx] = nullptr;
    return true;
}

bool VjOsExceptionContext::has_handler(OsExcVector vector_id) const noexcept {
    const size_t idx = static_cast<size_t>(vector_id);
    return (idx < kOsExcVectorCount) && static_cast<bool>(handlers_[idx]);
}

OsExcDispatchResult VjOsExceptionContext::dispatch(const OsExcEvent& ev, PPCContext& ctx) {
    OsExcDispatchResult res{};
    res.vector_id = ev.vector_id;
    const size_t idx = static_cast<size_t>(ev.vector_id);

    ctx.srr0 = ev.fault_pc;
    ctx.srr1 = ctx.msr;
    res.saved_srr0 = ctx.srr0;
    res.saved_srr1 = ctx.srr1;

    if (idx < kOsExcVectorCount) {
        counts_[idx] += 1ull;
        total_dispatches_ += 1ull;
        if (handlers_[idx]) {
            res.handled = handlers_[idx](ev, ctx);
        }
    }
    res.total_dispatches = total_dispatches_;
    return res;
}

uint64_t VjOsExceptionContext::dispatch_count(OsExcVector vector_id) const noexcept {
    const size_t idx = static_cast<size_t>(vector_id);
    return (idx < kOsExcVectorCount) ? counts_[idx] : 0ull;
}

OsExcBackchainReport VjOsExceptionContext::walk_backchain(
    uint32_t initial_sp,
    const OsExcReadBe32Fn& read_be32_fn,
    size_t max_depth
) {
    OsExcBackchainReport rep{};
    if (!read_be32_fn) {
        rep.terminated_by_read_fail = true;
        return rep;
    }

    std::unordered_set<uint32_t> visited;
    uint32_t sp = initial_sp;

    for (size_t depth = 0u; depth < max_depth; ++depth) {
        if (sp == 0u || sp == 0xFFFFFFFFu) {
            rep.terminated_by_zero = true;
            return rep;
        }
        if ((sp & 3u) != 0u) {
            rep.terminated_by_unaligned = true;
            return rep;
        }
        if (!visited.insert(sp).second) {
            rep.terminated_by_cycle = true;
            return rep;
        }

        uint32_t next_sp = 0u;
        uint32_t saved_lr = 0u;
        if (!read_be32_fn(sp, next_sp) || !read_be32_fn(sp + 4u, saved_lr)) {
            rep.terminated_by_read_fail = true;
            return rep;
        }

        rep.frames.push_back(OsExcFrameInfo{sp, next_sp, saved_lr});
        if (next_sp == 0u || next_sp == 0xFFFFFFFFu) {
            rep.terminated_by_zero = true;
            return rep;
        }
        if (next_sp <= sp || visited.count(next_sp) != 0u) {
            rep.terminated_by_cycle = true;
            return rep;
        }
        sp = next_sp;
    }

    rep.truncated_by_depth = true;
    return rep;
}

} // namespace vj::runtime
