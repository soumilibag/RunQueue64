#include "../kernel/memory/pages.hpp"
#include "../kernel/user/frames.hpp"
#include <initializer_list>
#include <cassert>
#include <cstring>

alignas(4096) static unsigned char ram[32 * 4096];
static void fragmentation() {
    limine_memmap_entry partial{1, sizeof(ram)-1, LIMINE_MEMMAP_USABLE};
    limine_memmap_entry overflow{UINTPTR_MAX-127, 256, LIMINE_MEMMAP_USABLE};
    limine_memmap_entry* entries[] = {&overflow, &partial};
    limine_memmap_response map{0, 2, entries};
    PagePool pool;
    assert(pool.init(map, uintptr_t(ram)) && pool.capacity() == 30);
    uintptr_t frames[30];
    for (auto& frame : frames) {
        frame = pool.take();
        assert(frame);
    }
    assert(!pool.init(map, uintptr_t(ram)) && !pool.remaining());
    for (unsigned i = 0; i < 30; i += 2) assert(pool.release(frames[i]));
    assert(pool.remaining() == 15 && !pool.take(2));
    assert(pool.release(frames[3]));
    assert(pool.take(3) == frames[2]);
    assert(pool.take() == frames[0]);
    assert(pool.release(frames[2], 3));
    for (unsigned i = 1; i < 30; i += 2)
        if (i != 3) assert(pool.release(frames[i]));
    assert(pool.release(frames[0]) && pool.remaining() == 30);
    assert(!pool.check() && pool.remaining() == 30);
}

static void guest_frames() {
    limine_memmap_entry region{0, sizeof(ram), LIMINE_MEMMAP_USABLE};
    auto* entry = &region;
    limine_memmap_response map{0, 1, &entry};
    PagePool pool;
    assert(pool.init(map, uintptr_t(ram)));
    users::Frames client, server;
    const auto reserved = pool.capacity() - 8;
    auto hold = pool.take(reserved);
    assert(hold && pool.remaining() == 8);
    assert(!client.reserve_pair(pool, server));
    assert(!client.base && !server.base && pool.remaining() == 8);
    assert(pool.release(hold, reserved));
    assert(client.reserve_pair(pool, server));
    for (auto* guest : {&client, &server}) {
        auto* block = reinterpret_cast<unsigned char*>(guest->base);
        std::memset(block, 0xab, 8 * 4096);
        assert(guest->release(pool));
        for (unsigned i = 0; i < 8 * 4096; ++i) assert(!block[i]);
    }
    assert(pool.remaining() == pool.capacity());
}

int main() {
    guest_frames();
    fragmentation();
    std::memset(ram, 0x77, sizeof ram);
    limine_memmap_entry low{0, 8*4096, LIMINE_MEMMAP_USABLE};
    limine_memmap_entry gap{8*4096, 8*4096, LIMINE_MEMMAP_RESERVED};
    limine_memmap_entry high{16*4096, 16*4096, LIMINE_MEMMAP_USABLE};
    limine_memmap_entry* entries[] = {&low, &gap, &high};
    limine_memmap_response map{0, 3, entries};
    PagePool pool;
    assert(pool.init(map, uintptr_t(ram)) && pool.capacity() == 22);
    assert(!pool.take(1, 1ull << 63) && !pool.take(1, 64));
    assert(!pool.release(uintptr_t(ram)) && !pool.release(uintptr_t(ram) + 16*4096));
    assert(!pool.release(uintptr_t(ram) + sizeof ram));
    assert(!pool.take(0) && !pool.take(1, 3) && !pool.take(16) && !pool.take(~0ul));
    auto block = pool.take(8, 8, true);
    assert(pool.physical(block) == 24*4096 && !pool.release(block, 7));
    assert(!pool.release(block+4096) && !pool.release(block, ~0ul));
    assert(!pool.release(block+1));
    std::memset(reinterpret_cast<void*>(block), 0xab, 8*4096);
    assert(pool.release(block, 8) && pool.take(8, 8, true) == block);
    for (unsigned i = 24*4096; i < sizeof ram; ++i) assert(!ram[i]);
    uintptr_t frames[14];
    for (auto& f : frames) { f = pool.take(); assert(f); }
    assert(!pool.take() && !pool.remaining());
    assert(!pool.release(frames[0], 2));
    for (auto f : frames) assert(pool.release(f) && !pool.release(f));
    assert(pool.release(block, 8) && pool.remaining() == pool.capacity());
    for (unsigned i = 8*4096; i < 16*4096; ++i) assert(ram[i] == 0x77);
}
