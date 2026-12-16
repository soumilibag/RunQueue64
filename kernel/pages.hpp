#pragma once
#include <limine.h>

// Reserve a small pool from one usable region. Only the shell allocates,
// with interrupts masked. A set bit denotes an outstanding 4 KiB page.
class PagePool {
    uintptr_t base = 0;
    uint64_t used = 0;
public:
    bool init(const limine_memmap_response& map, uintptr_t offset) {
        for (unsigned i = 0; i < map.entry_count; ++i) {
            auto& e = *map.entries[i];
            if (e.type != LIMINE_MEMMAP_USABLE || e.length < 64 * 4096) continue;
            base = offset + e.base;
            return true;
        }
        return false;
    }
    uintptr_t take() {
        if (!base || used == ~0ul) return 0;
        unsigned slot = __builtin_ctzll(~used);
        used |= 1ul << slot;
        return base + slot * 4096;
    }
    bool release(uintptr_t address) {
        auto delta = address - base;
        if (delta >= 64 * 4096 || delta % 4096) return false;
        auto bit = 1ul << (delta / 4096);
        if (!(used & bit)) return false;
        used &= ~bit;
        return true;
    }
    bool check() {
        if (used || !base) return false;
        auto first = take();
        if (release(first+1) || !release(first) || release(first)) return false;
        for (unsigned i = 0; i < 64; ++i) {
            auto page = take();
            if (!page) return false;
            *reinterpret_cast<volatile unsigned*>(page) = i;
        }
        if (take()) return false;
        for (unsigned i = 0; i < 64; ++i) {
            auto page = first + i * 4096;
            if (*reinterpret_cast<volatile unsigned*>(page) != i || !release(page)) return false;
        }
        return !used;
    }
};
