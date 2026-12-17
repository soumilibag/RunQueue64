#pragma once

struct Task {
    unsigned long* stack;
    unsigned ready_at;
    unsigned runs;
    unsigned max_wait;
    bool woke;
};

enum class Reason { rotation, wakeup, aging, longest_wait };
struct Choice {
    unsigned index;
    Reason reason;
};

inline Choice choose(const Task (&tasks)[3], unsigned next, unsigned now, bool adaptive) {
    unsigned first = 3, oldest = 3, awake = 3;
    unsigned near_limit = 0;
    for (unsigned offset = 0; offset < 3; ++offset) {
        unsigned i = (next + offset) % 3;
        if (tasks[i].ready_at > now) continue;
        if (now - tasks[i].ready_at >= 2) ++near_limit;
        if (first == 3) first = i;
        if (awake == 3 && tasks[i].woke) awake = i;
        if (oldest == 3 || tasks[i].ready_at < tasks[oldest].ready_at) oldest = i;
    }
    // Two compute workers are always runnable. If both reach two ticks
    // together, dispatch one now. Only one can run at the three-tick limit.
    if (adaptive && (near_limit >= 2 || now - tasks[oldest].ready_at >= 3))
        return {oldest, Reason::aging};
    if (adaptive && awake != 3) return {awake, Reason::wakeup};
    // Restarting rotation after every periodic input favors its neighbor.
    // Preserve CPU service order across wake-ups, rotating only on ties.
    if (adaptive) return {oldest, Reason::longest_wait};
    return {first, Reason::rotation};
}
