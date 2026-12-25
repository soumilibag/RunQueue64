#pragma once
#include <limine.h>
#include "../arch/interrupt_guard.hpp"

// Each usable extent stores its own descriptor and one byte per frame
// at the front. Reserved memory and descriptor pages are never returned.
class PagePool {
    static constexpr uintptr_t page = 4096;
    enum Tag : unsigned char { free_page, head, tail };
    struct Region {
        Region* next;
        uintptr_t start;
        uintptr_t count;
        uintptr_t hint;
        Tag* tags;
    };
    Region* first = nullptr;
    uintptr_t offset = 0, total = 0, available = 0;
public:
    bool init(const limine_memmap_response& map, uintptr_t direct_map) {
        if (first) return false;
        offset = direct_map;
        for (uintptr_t i = 0; i < map.entry_count; ++i) {
            const auto& e = *map.entries[i];
            if (e.type != LIMINE_MEMMAP_USABLE || e.base + e.length < e.base) continue;
            uintptr_t base = (e.base + page - 1) & ~(page - 1);
            if (base < e.base || base >= e.base + e.length) continue;
            auto count = (e.base + e.length - base) / page;
            auto metadata = (sizeof(Region) + count + page - 1) / page;
            if (count <= metadata || !(base + offset)) continue;
            auto* r = reinterpret_cast<Region*>(base + offset);
            r->next = first;
            r->start = base + metadata * page;
            r->count = count - metadata;
            r->hint = 0;
            r->tags = reinterpret_cast<Tag*>(r + 1);
            for (uintptr_t j = 0; j < r->count; ++j) r->tags[j] = free_page;
            first = r;
            total += r->count;
        }
        available = total;
        return first != nullptr;
    }
    uintptr_t capacity() const { return total; }
    uintptr_t remaining() const { return available; }
    uintptr_t physical(uintptr_t address) const { return address - offset; }
    uintptr_t direct(uintptr_t physical_address) const { return physical_address + offset; }

    uintptr_t take(uintptr_t n = 1, uintptr_t align_frames = 1, bool zero = false) {
        InterruptGuard guard;
        if (!n || n > available || !align_frames || (align_frames & (align_frames - 1))) return 0;
        for (Region* r = first; r; r = r->next) {
            if (n > r->count) continue;
            uintptr_t i = r->hint;
            while (i <= r->count - n) {
                auto pad = (0 - (r->start / page + i)) & (align_frames - 1);
                if (pad > r->count - n - i) break;
                i += pad;
                uintptr_t j = 0;
                while (j < n && r->tags[i + j] == free_page) ++j;
                if (j != n) { i += j + 1; continue; }
                r->tags[i] = head;
                for (j = 1; j < n; ++j) r->tags[i + j] = tail;
                available -= n;
                // A large or aligned request can skip smaller free holes.
                // Only advance past frames known to be occupied.
                if (i == r->hint) {
                    r->hint += n;
                    while (r->hint < r->count && r->tags[r->hint] != free_page) ++r->hint;
                }
                auto addr = offset + r->start + i * page;
                if (zero) {
                    auto* words = reinterpret_cast<uint64_t*>(addr);
                    for (j = 0; j < n * page / sizeof(*words); ++j) words[j] = 0;
                }
                return addr;
            }
        }
        return 0;
    }

    bool release(uintptr_t address, uintptr_t n = 1) {
        InterruptGuard guard;
        if (!n || !address || (address & (page - 1))) return false;
        for (Region* r = first; r; r = r->next) {
            auto i = (physical(address) - r->start) / page;
            if (i >= r->count || n > r->count - i) continue;
            if (r->tags[i] != head || (i+n < r->count && r->tags[i+n] == tail)) return false;
            for (uintptr_t j = 1; j < n; ++j) if (r->tags[i+j] != tail) return false;
            for (uintptr_t j = 0; j < n; ++j) r->tags[i+j] = free_page;
            available += n;
            if (i < r->hint) r->hint = i;
            return true;
        }
        return false;
    }

    bool check() {
        InterruptGuard guard;
        auto before = remaining();
        auto addr = take(64, 16);
        if (!addr) return false;
        auto* words = reinterpret_cast<volatile uint64_t*>(addr);
        bool ok = !(physical(addr) % 65536) && !release(addr) && !release(addr + page, 63);
        for (unsigned i = 0; i < 64 * 512; ++i) words[i] = i + 1;
        if (!release(addr, 64)) return false;
        if (release(addr, 64)) return false;
        auto clean = take(64, 16, true);
        if (!clean) return false;
        ok &= clean == addr;
        auto* recycled = reinterpret_cast<volatile uint64_t*>(clean);
        for (unsigned i = 0; i < 64 * 512; ++i) ok &= recycled[i] == 0;
        return release(clean, 64) && ok && remaining() == before && available == total;
    }
};
