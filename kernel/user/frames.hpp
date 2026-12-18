#pragma once
#include "../memory/pages.hpp"

namespace users {
struct Frames {
    static constexpr unsigned count = 8;
    uintptr_t base = 0;

    bool release(PagePool& pool) {
        if (!base) return true;
        // Erase guest data and page tables before another owner can reuse them.
        auto* bytes = reinterpret_cast<volatile unsigned char*>(base);
        for (unsigned i = 0; i < count * 4096; ++i) bytes[i] = 0;
        if (!pool.release(base, count)) return false;
        base = 0;
        return true;
    }

    bool reserve_pair(PagePool& pool, Frames& peer) {
        if (base || peer.base || this == &peer) return false;
        base = pool.take(count, 1, true);
        if (!base) return false;
        peer.base = pool.take(count, 1, true);
        if (peer.base) return true;
        release(pool);
        return false;
    }
};
}
