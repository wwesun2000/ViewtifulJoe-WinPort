#pragma once

// ============================================================================
// Viewtiful Joe WinPort — GX Vertex Declaration Cache & SPIR-V/HLSL
// Attribute Layout Matcher (48-byte vj::GXVertex invariant)
// Standalone C++20, zero <d3d11.h> / <vulkan/vulkan.h> dependency.
// Uses distinct VtxFmt* identifiers to coexist cleanly with
// vj_gx_types.hpp and vj_host_common.hpp.
// ============================================================================

#include "vj_gx_types.hpp"

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace vj::gfx {

inline constexpr uint32_t kVtxFmtCanonicalStride = 48u;
static_assert(sizeof(vj::GXVertex) == kVtxFmtCanonicalStride, "vj::GXVertex must be 48 bytes");

inline constexpr uint32_t kVtxAttrBitPos  = (1u << 0u);
inline constexpr uint32_t kVtxAttrBitNrm  = (1u << 1u);
inline constexpr uint32_t kVtxAttrBitClr0 = (1u << 2u);
inline constexpr uint32_t kVtxAttrBitTex0 = (1u << 3u);
inline constexpr uint32_t kVtxAttrBitTex1 = (1u << 4u);
inline constexpr uint32_t kVtxAttrBitTex2 = (1u << 5u);
inline constexpr uint32_t kVtxAttrBitTex3 = (1u << 6u);

enum class VtxFmtAttributeId : uint8_t {
    Pos  = 0u,
    Nrm  = 1u,
    Clr0 = 2u,
    Tex0 = 3u,
    Tex1 = 4u,
    Tex2 = 5u,
    Tex3 = 6u
};

enum class VtxFmtDataFormat : uint8_t {
    Float2 = 0u, // R32G32_FLOAT (8 bytes)
    Float3 = 1u, // R32G32B32_FLOAT (12 bytes)
    Float4 = 2u  // R32G32B32A32_FLOAT (16 bytes)
};

struct VtxFmtAttributeDesc {
    VtxFmtAttributeId attr_id        = VtxFmtAttributeId::Pos;
    uint32_t          spirv_location = 0u;
    std::string_view  hlsl_semantic{};
    uint32_t          semantic_index = 0u;
    VtxFmtDataFormat  format         = VtxFmtDataFormat::Float3;
    uint32_t          byte_offset    = 0u;
    uint32_t          byte_size      = 12u;
};

struct VtxFmtLayoutKey {
    uint32_t attr_mask  = kVtxAttrBitPos | kVtxAttrBitNrm | kVtxAttrBitClr0 | kVtxAttrBitTex0;
    uint32_t vtx_stride = kVtxFmtCanonicalStride;

    [[nodiscard]] bool operator==(const VtxFmtLayoutKey&) const noexcept = default;
};

struct VtxFmtCompiledDecl {
    uint32_t                         decl_id           = 0u;
    uint64_t                         key_hash          = 0ull;
    VtxFmtLayoutKey                  key{};
    bool                             compatible_48b    = false;
    std::vector<VtxFmtAttributeDesc> attributes;
};

struct VtxFmtCacheStats {
    size_t   cached_decls = 0u;
    uint64_t cache_hits   = 0ull;
    uint64_t cache_misses = 0ull;
};

class VjGxVertexFmtCache {
public:
    VjGxVertexFmtCache() = default;

    void reset() noexcept;

    // Interns a Dolphin vertex attribute mask and builds matching SPIR-V/HLSL attribute layout.
    [[nodiscard]] const VtxFmtCompiledDecl& get_or_build(const VtxFmtLayoutKey& key);

    [[nodiscard]] static uint64_t hash_layout_key(const VtxFmtLayoutKey& key) noexcept;
    [[nodiscard]] static bool is_compatible_with_gx_vertex(const VtxFmtCompiledDecl& decl) noexcept;
    [[nodiscard]] static const VtxFmtAttributeDesc* find_attribute(
        const VtxFmtCompiledDecl& decl,
        VtxFmtAttributeId attr_id
    ) noexcept;

    [[nodiscard]] VtxFmtCacheStats stats() const noexcept;

private:
    static VtxFmtCompiledDecl build_decl(uint32_t decl_id, uint64_t key_hash, const VtxFmtLayoutKey& key);

    uint32_t                        next_decl_id_ = 1u;
    uint64_t                        cache_hits_   = 0ull;
    uint64_t                        cache_misses_ = 0ull;
    std::vector<VtxFmtCompiledDecl> cache_;
};

} // namespace vj::gfx
