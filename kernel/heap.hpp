#pragma once
#include <stdint.h>

// First-fit arena for small kernel objects. Keeping extents outside the
// payload lets release reject interior pointers without reading user data.
class Heap {
    static constexpr unsigned unit = 16;
    static constexpr unsigned count = 1024;
    alignas(unit) unsigned char storage[count * unit]{};
    uint16_t spans[count]{};
    unsigned occupied = 0;
public:
    unsigned available() const { return (count - occupied) * unit; }

    void* take(unsigned bytes) {
        if (!bytes || bytes > available()) return nullptr;
        unsigned need = (bytes + unit - 1) / unit;
        unsigned run = 0;
        for (unsigned i = 0; i < count;) {
            if (spans[i]) {
                i += spans[i];
                run = 0;
            } else {
                ++i;
                if (++run == need) {
                    spans[i - need] = need;
                    occupied += need;
                    return storage + (i - need) * unit;
                }
            }
        }
        return nullptr;
    }

    bool release(void* ptr) {
        auto offset = uintptr_t(ptr) - uintptr_t(storage);
        if (offset >= sizeof(storage) || offset % unit) return false;
        auto& size = spans[offset / unit];
        if (!size) return false;
        occupied -= size;
        size = 0;
        return true;
    }
};
