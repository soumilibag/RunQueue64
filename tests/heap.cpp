#include "../kernel/memory/heap.hpp"
#include <cassert>
#include <random>
#include <cstring>

// Compare each first-fit allocation against a separate byte occupancy map.
// Verify the payload before each free to detect overlapping live objects.
static void randomized() {
    Heap heap;
    struct Allocation {
        unsigned char* ptr;
        unsigned bytes;
        unsigned offset;
    } slots[128]{};
    bool busy[1024]{};
    auto* base = static_cast<unsigned char*>(heap.take(16384));
    assert(base && heap.release(base));
    std::mt19937 rng(0x52513634);
    unsigned available = 16384;
    for (unsigned step = 0; step < 100000 + 128; ++step) {
        bool draining = step >= 100000;
        unsigned id = draining ? step - 100000 : rng() % 128;
        auto& entry = slots[id];
        if (entry.ptr) {
            for (unsigned j = 0; j < entry.bytes; ++j) assert(entry.ptr[j] == id);
            unsigned units = (entry.bytes + 15) / 16;
            assert(heap.release(entry.ptr));
            assert(!heap.release(entry.ptr));
            for (unsigned j = 0; j < units; ++j) busy[entry.offset + j] = false;
            available += units * 16;
            entry = {};
        } else if (!draining) {
            unsigned bytes = 1 + rng() % 768;
            unsigned units = (bytes + 15) / 16, start = 0;
            while (start + units <= 1024) {
                unsigned j = 0;
                while (j < units && !busy[start + j]) ++j;
                if (j == units) break;
                start += j + 1;
            }
            auto* p = static_cast<unsigned char*>(heap.take(bytes));
            if (start + units > 1024) assert(!p);
            else {
                assert(p == base + start * 16 && uintptr_t(p) % 16 == 0);
                std::memset(p, id, bytes);
                entry = {p, bytes, start};
                for (unsigned j = 0; j < units; ++j) busy[start + j] = true;
                available -= units * 16;
            }
        }
        assert(heap.available() == available);
    }
    assert(heap.available() == 16384 && !heap.release(nullptr));
}

int main() {
    randomized();
    Heap heap;
    unsigned capacity = heap.available();
    assert(!heap.take(0) && !heap.take(~0u));
    auto* a = static_cast<unsigned char*>(heap.take(17));
    auto* b = heap.take(16);
    auto* c = heap.take(capacity - 48);
    assert(a && b && c && !heap.take(1));
    assert(!heap.release(a + 1) && !heap.release(a + 16));
    assert(heap.release(a) && !heap.release(a));
    assert(heap.release(c) && !heap.take(capacity - 16));
    assert(heap.release(b) && heap.take(capacity) == a);
    assert(heap.release(a) && heap.available() == capacity);
}
