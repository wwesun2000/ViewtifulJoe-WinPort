#include "vj_hd_tex_hasher.hpp"

#include <cstdint>
#include <iostream>
#include <vector>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check_true(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_EXPECT(expr) check_true(static_cast<bool>(expr), #expr, __LINE__)

void test_gc_format_byte_estimators() {
    using H = vj::gfx::VjHdTexHasher;
    using F = vj::gfx::HdTexHashFormat;

    // 64x64 texture sizes across all 11 GameCube formats
    VJ_EXPECT(H::estimate_gc_texture_bytes(64u, 64u, F::I4) == 2048u);
    VJ_EXPECT(H::estimate_gc_texture_bytes(64u, 64u, F::C4) == 2048u);
    VJ_EXPECT(H::estimate_gc_texture_bytes(64u, 64u, F::CMPR) == 2048u);
    VJ_EXPECT(H::estimate_gc_texture_bytes(64u, 64u, F::I8) == 4096u);
    VJ_EXPECT(H::estimate_gc_texture_bytes(64u, 64u, F::IA4) == 4096u);
    VJ_EXPECT(H::estimate_gc_texture_bytes(64u, 64u, F::C8) == 4096u);
    VJ_EXPECT(H::estimate_gc_texture_bytes(64u, 64u, F::IA8) == 8192u);
    VJ_EXPECT(H::estimate_gc_texture_bytes(64u, 64u, F::RGB565) == 8192u);
    VJ_EXPECT(H::estimate_gc_texture_bytes(64u, 64u, F::RGB5A3) == 8192u);
    VJ_EXPECT(H::estimate_gc_texture_bytes(64u, 64u, F::C14X2) == 8192u);
    VJ_EXPECT(H::estimate_gc_texture_bytes(64u, 64u, F::RGBA8) == 16384u);
    VJ_EXPECT(H::estimate_gc_texture_bytes(0u, 64u, F::RGBA8) == 0u);
}

void test_ci8_palette_swap_determinism() {
    std::vector<uint8_t> texels(4096u, uint8_t{0x3Au});
    std::vector<uint8_t> pal_a(512u, uint8_t{0x11u});
    std::vector<uint8_t> pal_b(512u, uint8_t{0x22u});

    const auto k_a1 = vj::gfx::VjHdTexHasher::compute_texture_key(64u, 64u, vj::gfx::HdTexHashFormat::C8, texels, pal_a);
    const auto k_a2 = vj::gfx::VjHdTexHasher::compute_texture_key(64u, 64u, vj::gfx::HdTexHashFormat::C8, texels, pal_a);
    const auto k_b  = vj::gfx::VjHdTexHasher::compute_texture_key(64u, 64u, vj::gfx::HdTexHashFormat::C8, texels, pal_b);

    VJ_EXPECT(k_a1.is_paletted);
    VJ_EXPECT(k_a1.dolphin_id == k_a2.dolphin_id);
    VJ_EXPECT(k_a1.tex_hash == k_b.tex_hash);
    VJ_EXPECT(k_a1.tlut_hash != k_b.tlut_hash);
    VJ_EXPECT(k_a1.dolphin_id != k_b.dolphin_id);
    VJ_EXPECT(k_a1.dolphin_id.find("tex1_64x64_") == 0u);

    // Non-paletted CMPR ignores TLUT
    const auto k_cmpr = vj::gfx::VjHdTexHasher::compute_texture_key(64u, 64u, vj::gfx::HdTexHashFormat::CMPR, texels);
    VJ_EXPECT(!k_cmpr.is_paletted);
    VJ_EXPECT(k_cmpr.tlut_hash == 0ull);
    VJ_EXPECT(k_cmpr.dolphin_id.find("_14") != std::string::npos);
}

void test_frame_budget_throttling_and_dedup() {
    vj::gfx::VjHdTexHasher hasher;
    VJ_EXPECT(hasher.stats().max_cached_textures >= 2048u);

    std::vector<uint8_t> buf(64u, uint8_t{0u});
    std::vector<std::string> ids;
    for (uint8_t i = 0u; i < 6u; ++i) {
        buf[0] = i;
        const auto k = vj::gfx::VjHdTexHasher::compute_texture_key(16u, 16u, vj::gfx::HdTexHashFormat::RGBA8, buf);
        ids.push_back(k.dolphin_id);
        VJ_EXPECT(hasher.enqueue_upload(k, 1024u));
    }
    // Duplicate enqueue rejected
    buf[0] = 0u;
    const auto dup = vj::gfx::VjHdTexHasher::compute_texture_key(16u, 16u, vj::gfx::HdTexHashFormat::RGBA8, buf);
    VJ_EXPECT(!hasher.enqueue_upload(dup, 1024u));
    VJ_EXPECT(hasher.stats().pending_uploads == 6u);

    // Frame 1 budget: max 4 uploads, max 2048 bytes -> uploads exactly 2
    VJ_EXPECT(hasher.process_frame_budget(4u, 2048u) == 2u);
    VJ_EXPECT(hasher.is_cached(ids[0]) && hasher.is_cached(ids[1]));
    VJ_EXPECT(!hasher.is_cached(ids[2]));
    VJ_EXPECT(hasher.stats().pending_uploads == 4u);

    // Frame 2 budget: max 4 uploads, max 8192 bytes -> drains remaining 4
    VJ_EXPECT(hasher.process_frame_budget(4u, 8192u) == 4u);
    VJ_EXPECT(hasher.stats().pending_uploads == 0u);
    VJ_EXPECT(hasher.stats().completed_uploads == 6ull);
    VJ_EXPECT(hasher.stats().bytes_uploaded == 6144ull);
}

} // namespace

int main() {
    test_gc_format_byte_estimators();
    test_ci8_palette_swap_determinism();
    test_frame_budget_throttling_and_dedup();

    std::cout << "test_hd_tex_hasher: " << g_assertions << " assertions, "
              << g_failures << " failures.\n";
    return (g_failures == 0) ? 0 : 1;
}
