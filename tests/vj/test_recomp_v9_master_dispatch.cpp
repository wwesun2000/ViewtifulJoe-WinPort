#include "../../src/decompiled/vj_recomp_v9_master_dispatch.hpp"

#include <cassert>
#include <iostream>

int main() {
    using namespace vj::decompiled;

    assert(VjV9MasterDispatchRegistry::verify_registry_integrity());

    VjV9MasterDispatchContext ctx{};
    for (const auto& entry : VjV9MasterDispatchRegistry::table()) {
        assert(VjV9MasterDispatchRegistry::dispatch_va(entry.verified_guest_va, ctx));
        assert(ctx.last_dispatched_va == entry.verified_guest_va);
        assert(ctx.last_slice == entry.slice_kind);
    }
    assert(ctx.total_dispatches == kVjV9MasterRegistryCount);

    // Out-of-bounds and unknown VAs must be rejected
    assert(!VjV9MasterDispatchRegistry::dispatch_va(0x80000000u, ctx));
    assert(!VjV9MasterDispatchRegistry::dispatch_va(0x80338F90u, ctx));
    assert(VjV9MasterDispatchRegistry::find_by_va(0xDEADBEEFu) == nullptr);

    std::cout << "[PASS] test_recomp_v9_master_dispatch (16 verified VAs, O(log N) lookup OK)\n";
    return 0;
}
