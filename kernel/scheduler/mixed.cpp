#include "kernel.hpp"
#include <initializer_list>

namespace {
constexpr unsigned quota = 20, requests = 15;
unsigned interactive_from;
unsigned finished[max_tasks];
volatile Word work[max_tasks];

// Compute jobs use a fixed amount of CPU time. Interactive jobs run a short
// burst and sleep, so most of their slices end well before the next tick.
void mixed_job(unsigned id) {
    if (id < interactive_from) {
        while (jobs.slices(id) < quota) work[id] = work[id] + 1;
    } else {
        for (unsigned i = 0; i < requests; ++i) {
            for (unsigned j = 0; j < 5000; ++j) work[id] = work[id] + 1;
            Jobs::sleep(4);
        }
    }
    finished[id] = jobs.ticks;
}

void field(const char* name, Word value) {
    print(name); number(value);
}

bool run_mix(unsigned count, Policy policy) {
    const auto bytes = heap.available();
    const auto frames = pages.remaining();
    const auto previous = jobs.policy;
    jobs.policy = policy;
    unsigned spawned = 0;
    while (spawned < count &&
           jobs.spawn(heap, pages, mixed_job, spawned < interactive_from ? 1 : 0)) ++spawned;
    bool ok = spawned == count && jobs.run();
    jobs.policy = previous;

    unsigned wakes = 0, wake_wait = 0, input_max = 0, compute_max = 0;
    unsigned first = ~0u, last = 0;
    for (unsigned i = 0; ok && i < count; ++i) {
        const auto& stats = jobs.stats(i);
        if (i < interactive_from) {
            if (stats.max_wait > compute_max) compute_max = stats.max_wait;
            if (finished[i] < first) first = finished[i];
            if (finished[i] > last) last = finished[i];
        } else {
            wakes += stats.wakes;
            wake_wait += stats.wake_wait;
            if (stats.max_wait > input_max) input_max = stats.max_wait;
        }
    }
    ok &= jobs.reap(heap, pages);
    ok &= bytes == heap.available() && frames == pages.remaining();
    // The adaptive policy promises this bound for every runnable job.
    if (policy == Policy::adaptive) ok &= input_max <= count && compute_max <= count;
    print(policy_names[unsigned(policy)]);
    if (!ok) { print(" mix failed\n"); return false; }
    field(" wakes=", wakes);
    field(" wake_wait=", wake_wait);
    field(" input_max=", input_max);
    field(" compute_max=", compute_max);
    field(" compute_done=", first);
    field("..", last);
    print("\n");
    return true;
}
}

void mixed(unsigned count) {
    interactive_from = count - (count >= 6 ? 2 : 1);
    number(interactive_from); print(" compute, ");
    number(count - interactive_from); print(" interactive | waits in ticks\n");
    for (auto policy : {Policy::round_robin, Policy::priority, Policy::mlfq, Policy::adaptive})
        if (!run_mix(count, policy)) return;
    print("Mixed workload verified\n");
}
