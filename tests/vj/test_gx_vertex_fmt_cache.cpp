#include "../../src/gfx/vj_gx_vertex_fmt_cache.hpp"

#include <cstddef>
#include <cstdint>
#include <iostream>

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

    // 1. Static & runtime 48-byte GXVertex layout invariants
    VJ_CHECK(sizeof(vj::GXVertex) == 48u);
    VJ_CHECK(offsetof(vj::GXVertex, pos) == 0u);
    VJ_CHECK(offsetof(vj::GXVertex, nrm) == 12u);
    VJ_CHECK(offsetof(vj::GXVertex, color0) == 24u);
    VJ_CHECK(offsetof(vj::GXVertex, uv0) == 40u);

    VjGxVertexFmtCache cache;

    // 2. Canonical POS|NRM|CLR0|TEX0 declaration build & cache hit reuse
    const VtxFmtLayoutKey full_key{
        kVtxAttrBitPos | kVtxAttrBitNrm | kVtxAttrBitClr0 | kVtxAttrBitTex0,
        kVtxFmtCanonicalStride
    };
    const auto& d1 = cache.get_or_build(full_key);
    VJ_CHECK(d1.decl_id == 1u);
    VJ_CHECK(d1.compatible_48b);
    VJ_CHECK(d1.attributes.size() == 4u);
    VJ_CHECK(cache.stats().cache_misses == 1ull);
    VJ_CHECK(cache.stats().cache_hits == 0ull);

    const auto& d1_again = cache.get_or_build(full_key);
    VJ_CHECK(d1_again.decl_id == d1.decl_id);
    VJ_CHECK(d1_again.key_hash == d1.key_hash);
    VJ_CHECK(cache.stats().cache_hits == 1ull);
    VJ_CHECK(cache.stats().cached_decls == 1u);

    // 3. Attribute offset & SPIR-V/HLSL metadata queries
    const auto* a_pos = VjGxVertexFmtCache::find_attribute(d1, VtxFmtAttributeId::Pos);
    const auto* a_nrm = VjGxVertexFmtCache::find_attribute(d1, VtxFmtAttributeId::Nrm);
    const auto* a_clr = VjGxVertexFmtCache::find_attribute(d1, VtxFmtAttributeId::Clr0);
    const auto* a_uv0 = VjGxVertexFmtCache::find_attribute(d1, VtxFmtAttributeId::Tex0);
    VJ_CHECK(a_pos != nullptr && a_pos->byte_offset == 0u  && a_pos->spirv_location == 0u && a_pos->hlsl_semantic == "POSITION");
    VJ_CHECK(a_nrm != nullptr && a_nrm->byte_offset == 12u && a_nrm->spirv_location == 1u && a_nrm->hlsl_semantic == "NORMAL");
    VJ_CHECK(a_clr != nullptr && a_clr->byte_offset == 24u && a_clr->spirv_location == 2u && a_clr->hlsl_semantic == "COLOR");
    VJ_CHECK(a_uv0 != nullptr && a_uv0->byte_offset == 40u && a_uv0->spirv_location == 3u && a_uv0->hlsl_semantic == "TEXCOORD");
    VJ_CHECK(VjGxVertexFmtCache::find_attribute(d1, VtxFmtAttributeId::Tex1) == nullptr);

    // 4. Subset mask (2D HUD: POS|CLR0|TEX0) stays 48-byte compatible
    const VtxFmtLayoutKey hud_key{
        kVtxAttrBitPos | kVtxAttrBitClr0 | kVtxAttrBitTex0,
        kVtxFmtCanonicalStride
    };
    const auto& d_hud = cache.get_or_build(hud_key);
    VJ_CHECK(d_hud.decl_id == 2u);
    VJ_CHECK(d_hud.compatible_48b);
    VJ_CHECK(d_hud.attributes.size() == 3u);
    VJ_CHECK(VjGxVertexFmtCache::find_attribute(d_hud, VtxFmtAttributeId::Nrm) == nullptr);

    // 5. Extended TEX1..TEX3 exceeds 48-byte stride -> flagged incompatible with 48-byte GXVertex
    const VtxFmtLayoutKey ext_key{
        kVtxAttrBitPos | kVtxAttrBitTex0 | kVtxAttrBitTex1 | kVtxAttrBitTex2,
        kVtxFmtCanonicalStride
    };
    const auto& d_ext = cache.get_or_build(ext_key);
    VJ_CHECK(!d_ext.compatible_48b);
    const auto* a_uv1 = VjGxVertexFmtCache::find_attribute(d_ext, VtxFmtAttributeId::Tex1);
    const auto* a_uv2 = VjGxVertexFmtCache::find_attribute(d_ext, VtxFmtAttributeId::Tex2);
    VJ_CHECK(a_uv1 != nullptr && a_uv1->byte_offset == 48u && a_uv1->semantic_index == 1u);
    VJ_CHECK(a_uv2 != nullptr && a_uv2->byte_offset == 56u && a_uv2->semantic_index == 2u);

    cache.reset();
    VJ_CHECK(cache.stats().cached_decls == 0u);

    std::cout << "VjGxVertexFmtCache tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
