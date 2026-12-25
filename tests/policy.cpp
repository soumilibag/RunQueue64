#include "../kernel/scheduler/policy.hpp"
#include "../kernel/scheduler/latency.hpp"
#include <cassert>
#include <algorithm>
#include <random>
#include <vector>
#include <cstdio>
#include <cstdlib>

static void distributions() {
    std::mt19937 rng(0x52513634);
    for (unsigned n = 1; n <= 500; ++n) {
        Histogram h;
        std::vector<unsigned> values;
        for (unsigned i = 0; i < n; ++i) {
            unsigned v = rng() % 64;
            values.push_back(v);
            assert(h.add(v));
        }
        std::sort(values.begin(), values.end());
        for (unsigned p = 1; p <= 100; ++p)
            assert(h.percentile(p) == int(values[(n * p - 1) / 100]));
        assert(h.percentile(0) == -1 && h.percentile(101) == -1);
    }
}

static void irregular_arrivals(bool adaptive) {
    std::mt19937 rng(0x52513634);
    Task tasks[3]{};
    tasks[2].woke = true;
    unsigned next = 0;
    for (unsigned tick = 0; tick < 1000000; ++tick) {
        for (unsigned i = 0; i < 3; ++i) {
            unsigned since = tasks[i].ready_at;
            if (since <= tick && tick - since > (adaptive ? 3u : 2u)) {
                std::fprintf(stderr, "adaptive=%d tick=%u task=%u ready_at=%u\n",
                             adaptive, tick, i, since);
                std::abort();
            }
        }
        auto id = choose(tasks, 3, next, tick, adaptive).index;
        assert(id < 3 && tasks[id].ready_at <= tick);
        // Alternate sustained contention with short, irregular bursts.
        unsigned delay = id == 2 && (tick / 1000) % 2 ? 1 + rng() % 12 : 1;
        tasks[id].ready_at = tick + delay;
        next = (id + 1) % 3;
    }
}

// The documented bound for any group size: a runnable task is dispatched
// within `count` ticks, however wake-ups, blocking and parking interleave.
static void group_bounds() {
    std::mt19937 rng(0x52513634);
    for (unsigned count = 1; count <= max_tasks; ++count) {
        Task group[max_tasks]{};
        unsigned next = 0, idle = 0;
        for (unsigned tick = 0; tick < 200000; ++tick) {
            // A tick can contain several dispatches when tasks block early.
            for (bool preempted = false; !preempted;) {
                for (unsigned i = 0; i < count; ++i)
                    assert(!runnable(group[i], tick) || tick - group[i].ready_at <= count);
                unsigned id = choose(group, count, next, tick, true).index;
                if (id == count) {
                    for (unsigned i = 0; i < count; ++i) assert(!runnable(group[i], tick));
                    ++idle;
                    break;
                }
                assert(runnable(group[id], tick));
                next = (id + 1) % count;
                unsigned action = rng() % 8;
                preempted = action > 2;
                group[id].woke = !preempted;
                group[id].ready_at = tick + 1 + (preempted ? 0 : rng() % 5);
                if (action == 0) group[id].parked = true;
                unsigned other = rng() % count;
                if (other != id && group[other].parked) {
                    group[other].parked = false;
                    group[other].ready_at = tick;
                    group[other].woke = true;
                }
            }
            // Model an external wake-up so no group stays parked forever.
            auto& task = group[rng() % count];
            if (task.parked) { task.parked = false; task.woke = true; task.ready_at = tick + 1; }
        }
        assert(idle);
    }
    Task parked[2]{};
    parked[0].parked = parked[1].parked = true;
    for (auto policy : {Policy::round_robin, Policy::adaptive, Policy::priority, Policy::mlfq})
        assert(PolicyQueue{}.pick(parked, 2, 0, 9, policy).index == 2);
}

int main() {
    group_bounds();
    for (auto policy : {Policy::priority, Policy::mlfq}) {
        Task group[3]{};
        group[2].ready_at = 1;
        group[2].priority = 0;
        group[2].woke = true;
        PolicyQueue queues;
        unsigned next = 0;
        for (unsigned tick = 0; tick < 4000; ++tick) {
            auto id = queues.pick(group, 3, next, tick, policy).index;
            assert(id < 3 && group[id].ready_at <= tick);
            if (policy == Policy::priority) assert((id == 2) == (tick % 4 == 1));
            if (policy == Policy::mlfq && tick == 1) assert(id == 1);
            group[id].ready_at = id == 2 ? group[id].ready_at + 4 : tick + 1;
            ++group[id].runs;
            queues.charge(id, id == 2);
            next = (id+1)%3;
        }
        assert(group[2].runs == 1000 && group[0].runs && group[1].runs);
    }
    // Continuous input used to win ticks 0, 1 and 2, leaving worker 1
    // waiting until tick 4. Reserve the last two slots for the tied pair.
    Task tied[3]{};
    tied[2].woke = true;
    tied[2].ready_at = 2;
    auto first = choose(tied, 3, 0, 2, true);
    assert(first.index == 0 && first.reason == Reason::aging);
    tied[0].ready_at = tied[2].ready_at = 3;
    assert(choose(tied, 3, 1, 3, true).index == 1);
    distributions();
    irregular_arrivals(true);
    irregular_arrivals(false);
    Histogram sample;
    assert(sample.percentile(50) == -1 && !sample.add(64));
    for (unsigned i = 0; i < 100; ++i) assert(sample.add(i / 2));
    assert(sample.percentile(50) == 24 && sample.percentile(95) == 47);
    assert(sample.percentile(99) == 49);
    for (unsigned policy = 0; policy < 2; ++policy) {
        Histogram input, compute;
        assert(replay(policy, input, compute));
        assert(input.bins[0] == (policy ? 1000u : 500u));
        assert(input.percentile(99) == (policy ? 0 : 1));
    }
    // Reproduce the phase bias seen when a wake-up restarts rotation.
    // Vary both the time of first arrival and the input period.
    for (unsigned period = 2; period <= 12; ++period) {
        for (unsigned phase = 0; phase < period; ++phase) {
            Task tasks[3]{};
            tasks[2].ready_at = phase;
            tasks[2].woke = true;
            unsigned next = 0;
            for (unsigned tick = 0; tick < 1200; ++tick) {
                // Check every tick, including workers that never get picked.
                for (unsigned cpu = 0; cpu < 2; ++cpu)
                    assert(tick - tasks[cpu].ready_at <= 3);
                auto selected = choose(tasks, 3, next, tick, true);
                assert(selected.index < 3);
                auto& t = tasks[selected.index];
                assert(t.ready_at <= tick);
                ++t.runs;
                t.ready_at = t.woke ? t.ready_at + period : tick + 1;
                next = (selected.index + 1) % 3;
                assert(tasks[0].runs <= tasks[1].runs + 1);
                assert(tasks[1].runs <= tasks[0].runs + 1);
            }
        }
    }
    Task tasks[3]{};
    tasks[1].ready_at = 3;
    tasks[2].ready_at = 3;
    tasks[2].woke = true;
    auto result = choose(tasks, 3, 2, 3, true);
    assert(result.index == 0 && result.reason == Reason::aging);
}
