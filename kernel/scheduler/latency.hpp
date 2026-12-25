#pragma once
#include "policy.hpp"

// Exact integer tick counts. Fail the experiment if a delay exceeds
// the histogram range instead of silently clipping a tail observation.
struct Histogram {
    unsigned bins[64]{};
    unsigned count = 0;
    bool add(unsigned delay) {
        if (delay >= 64) return false;
        ++bins[delay];
        ++count;
        return true;
    }
    int percentile(unsigned p) const {
        if (!count || !p || p > 100) return -1;
        auto rank = (1ULL * count * p + 99) / 100;
        for (unsigned i = 0; i < 64; ++i) {
            if (rank <= bins[i]) return i;
            rank -= bins[i];
        }
        return -1;
    }
};

// Replay the same input arrivals for both policies, independent of when
// the previous request was served. No timer or wall clock is involved.
inline bool replay(bool adaptive, Histogram& input, Histogram& compute) {
    Task tasks[3]{};
    tasks[2].ready_at = 1;
    tasks[2].woke = true;
    unsigned next = 0;
    for (unsigned tick = 0; tick < 4000; ++tick) {
        unsigned id = choose(tasks, 3, next, tick, adaptive).index;
        Task& t = tasks[id];
        if (!(id == 2 ? input : compute).add(tick - t.ready_at)) return false;
        t.ready_at = id == 2 ? t.ready_at + 4 : tick + 1;
        next = (id + 1) % 3;
    }
    return input.count == 1000 && compute.count == 3000;
}
