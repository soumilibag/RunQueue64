#include "kernel.hpp"
#include "latency.hpp"
Word* shell;
constinit Task tasks[3]{};
unsigned active, tick;
static Policy selected;
static constinit PolicyQueue queues{};
constexpr unsigned duration = 60;
constexpr const char* names[] = {"cpu-a", "cpu-b", "input"};
volatile Word counters[3];
Event events[duration];

template<unsigned id> [[noreturn]] void worker() {
    // No yield path. Only the hardware timer can return control to the shell.
    for (;;) counters[id] = counters[id] + 1;
}

extern "C" Word* dispatch(Word* frame) {
    if (frame[15] == 7) {
        event("Breakpoint handled");
        print("Breakpoint resumed at "); hex(frame[16]); print("\n");
        return frame;
    }
    if (frame[15] == 1) out(0x20, 0x20);
    if (users::running) return users::trap(frame);
    if (jobs.running) return jobs.schedule(frame);
    if (frame[15] == 0) {
        shell = frame;
        tick = 0;
        active = 2;
    } else {
        auto& last = tasks[active];
        last.stack = frame;
        ++last.runs;
        queues.charge(active, last.woke);
        ++tick;
        // One synthetic input request at ticks 1,5,9,... under both policies.
        last.ready_at = active == 2 ? last.ready_at + 4 : tick;
        if (tick == duration) return shell;
    }
    auto choice = queues.pick(tasks, 3, (active + 1) % 3, tick, selected);
    active = choice.index;
    auto& task = tasks[active];
    unsigned waited = tick - task.ready_at;
    if (waited > task.max_wait) task.max_wait = waited;
    events[tick] = {active, waited, choice.reason};
    return task.stack;
}

void experiment(bool adapt, bool trace, bool quiet) {
    capture(adapt ? Policy::adaptive : Policy::round_robin, trace, quiet);
}

void capture(Policy policy, bool trace, bool quiet) {
    selected = policy;
    queues = {};
    if (!quiet) { print(policy_names[unsigned(policy)]); print("\n"); }
    Word bases[3];
    void (*entries[])() = {worker<0>, worker<1>, worker<2>};
    for (unsigned i = 0; i < 3; ++i) {
        bases[i] = stacks::take(pages);
        if (!bases[i]) {
            while (i) stacks::release(pages, bases[--i]);
            print("No stack pages\n");
            return;
        }
        counters[i] = 0;
        auto* frame = initial_stack(bases[i], entries[i]);
        tasks[i] = {frame, unsigned(i == 2), 0, 0, i == 2, i == 2 ? 0u : 1u};
    }
    asm volatile("int $48" ::: "memory");
    // Keep serial output off the timer path so tracing cannot slow a slice.
    if (policy == Policy::round_robin || policy == Policy::adaptive)
        screen::record(policy == Policy::adaptive, events);
    unsigned wake_wait = 0;
    for (unsigned i = 0; i < duration; ++i) {
        auto e = events[i];
        if (e.task == 2) wake_wait += e.waited;
        if (trace && i < 12) {
            number(i); print("  "); print(names[e.task]);
            print(e.reason == Reason::aging ? "  aging" :
                  e.reason == Reason::wakeup ? "  wakeup" :
                  e.reason == Reason::priority ? "  priority" :
                  e.reason == Reason::feedback ? "  feedback" :
                  e.reason == Reason::longest_wait ? "  longest-wait" : "  rotation");
            print("  waited="); number(e.waited); print("\n");
        }
    }
    if (!quiet) {
        print("input wake wait: "); number(wake_wait);
        print(" ticks over "); number(tasks[2].runs); print(" wakes\n");
        for (unsigned i = 0; i < 3; ++i) {
            print(names[i]); print(" runs="); number(tasks[i].runs);
            print(" max_wait="); number(tasks[i].max_wait);
            print(" iterations="); number(counters[i]); print("\n");
        }
    }
    for (auto base : bases) {
        if (!stacks::release(pages, base)) print("Page release failed\n");
    }
}

void report(const char* name, const Histogram& h) {
    print(name); print(" n="); number(h.count);
    print(" p50="); number(h.percentile(50));
    print(" p95="); number(h.percentile(95));
    print(" p99="); number(h.percentile(99));
    print(" max="); number(h.percentile(100)); print("\n");
}

void latency() {
    print("Policy replay | simulated ticks\n");
    for (unsigned policy = 0; policy < 2; ++policy) {
        Histogram input, compute;
        if (!replay(policy, input, compute)) {
            print("Invalid sample set\n");
            return;
        }
        print(policy ? "Adaptive\n" : "Round robin\n");
        report("input", input);
        report("compute", compute);
    }
}
