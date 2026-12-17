#pragma once
#include "sync.hpp"

class Pipeline {
    struct Item { unsigned id, sequence; };
    Item buffer[8]{};
    bool seen[1000]{};
    unsigned capacity, produced = 0, consumed = 0;
    Mutex mutex;
    Semaphore spaces, items{0};
    bool valid = true;
public:
    constexpr explicit Pipeline(unsigned slots) : capacity(slots), spaces(slots) {}

    void work(Jobs& jobs, unsigned id) {
        bool producer = id >= 2;
        auto& available = producer ? spaces : items;
        auto& notify = producer ? items : spaces;
        for (unsigned i = 0; i < 500; ++i) {
            available.wait(jobs);
            if (!mutex.lock(jobs)) return;
            if (producer) {
                if (produced - consumed >= capacity) valid = false;
                buffer[produced % capacity] = {(id - 2) * 500 + i, produced};
                ++produced;
            } else {
                auto item = buffer[consumed % capacity];
                if (consumed >= produced || item.sequence != consumed ||
                    item.id >= 1000 || seen[item.id]) valid = false;
                else seen[item.id] = true;
                ++consumed;
            }
            if (!mutex.unlock(jobs)) return;
            notify.signal(jobs);
        }
    }
    unsigned full_waits() const { return spaces.waits(); }
    unsigned empty_waits() const { return items.waits(); }
    bool passed() const {
        if (!valid || produced != 1000 || consumed != produced) return false;
        for (bool delivered : seen) if (!delivered) return false;
        return true;
    }
};
