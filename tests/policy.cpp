#include "../kernel/policy.hpp"
#include <cassert>

int main() {
    // Reproduce the phase bias seen when a wake-up restarts rotation.
    // Vary both the time of first arrival and the input period.
    for (unsigned period = 2; period <= 12; ++period) {
        for (unsigned phase = 0; phase < period; ++phase) {
            Task tasks[3]{};
            tasks[2].ready_at = phase;
            tasks[2].woke = true;
            unsigned next = 0;
            for (unsigned tick = 0; tick < 1200; ++tick) {
                auto selected = choose(tasks, next, tick, true);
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
    auto result = choose(tasks, 2, 3, true);
    assert(result.index == 0 && result.reason == Reason::aging);
}
