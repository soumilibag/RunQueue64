#include "../kernel/memory/pages.hpp"
#include <cassert>
#include <cstring>

alignas(4096) static unsigned char ram[32 * 4096];
int main() {
    std::memset(ram, 0x77, sizeof ram);
    limine_memmap_entry low{0, 8*4096, LIMINE_MEMMAP_USABLE};
    limine_memmap_entry gap{8*4096, 8*4096, LIMINE_MEMMAP_RESERVED};
    limine_memmap_entry high{16*4096, 16*4096, LIMINE_MEMMAP_USABLE};
    limine_memmap_entry* entries[] = {&low, &gap, &high};
    limine_memmap_response map{0, 3, entries};
    PagePool pool;
    assert(pool.init(map, uintptr_t(ram)) && pool.capacity() == 22);
    assert(!pool.take(0) && !pool.take(1, 3) && !pool.take(16) && !pool.take(~0ul));
    auto block = pool.take(8, 8, true);
    assert(pool.physical(block) == 24*4096 && !pool.release(block, 7));
    assert(!pool.release(block+4096) && !pool.release(block, ~0ul));
    for (unsigned i = 24*4096; i < sizeof ram; ++i) assert(!ram[i]);
    uintptr_t frames[14];
    for (auto& f : frames) { f = pool.take(); assert(f); }
    assert(!pool.take() && !pool.remaining());
    assert(!pool.release(frames[0], 2));
    for (auto f : frames) assert(pool.release(f) && !pool.release(f));
    assert(pool.release(block, 8) && pool.remaining() == pool.capacity());
    for (unsigned i = 8*4096; i < 16*4096; ++i) assert(ram[i] == 0x77);
}
