#pragma once

struct Task {
    unsigned long* stack;
    unsigned ready_at;
    unsigned runs;
    unsigned max_wait;
    bool woke;
    unsigned priority = 1; // Lower values run first.
    bool parked = false;
};
constexpr unsigned max_tasks = 8;

enum class Reason { rotation, wakeup, aging, longest_wait, priority, feedback };
struct Choice {
    unsigned index; // Equal to the task count when nothing is runnable.
    Reason reason;
};

inline bool runnable(const Task& task, unsigned now) {
    return !task.parked && task.ready_at <= now;
}

inline Choice choose(const Task* tasks, unsigned count, unsigned next, unsigned now, bool adaptive) {
    unsigned first = count, oldest = count, awake = count;
    unsigned ages[max_tasks + 1]{};
    for (unsigned offset = 0; offset < count; ++offset) {
        unsigned i = (next + offset) % count;
        if (!runnable(tasks[i], now)) continue;
        unsigned waited = now - tasks[i].ready_at;
        ++ages[waited < count ? waited : count];
        if (first == count) first = i;
        if (awake == count && tasks[i].woke) awake = i;
        if (oldest == count || tasks[i].ready_at < tasks[oldest].ready_at) oldest = i;
    }
    if (first == count || !adaptive) return {first, Reason::rotation};
    // No runnable task may wait more than `count` ticks. The task with k
    // older ones ahead of it needs k further ticks, so a wake-up may jump
    // the line only while wait + k < count holds for every task.
    unsigned older = 0;
    for (unsigned waited = count; waited; --waited) {
        older += ages[waited];
        if (ages[waited] && waited + older > count) return {oldest, Reason::aging};
    }
    if (awake != count) return {awake, Reason::wakeup};
    // Restarting rotation after every periodic input favors its neighbor.
    // Preserve CPU service order across wake-ups, rotating only on ties.
    return {oldest, Reason::longest_wait};
}

enum class Policy { round_robin, adaptive, priority, mlfq };
constexpr const char* policy_names[] = {"Round robin", "Adaptive", "Priority", "MLFQ"};

// Selects a task under any policy and keeps the multilevel feedback state.
class PolicyQueue {
    unsigned level[max_tasks]{}, spent[max_tasks]{};
    unsigned boosted = 0;
public:
    // Report how the last slice ended. A task that blocks returns to the top
    // level. Others use allotments of one and two ticks before moving down.
    void charge(unsigned id, bool blocked) {
        if (blocked) level[id] = spent[id] = 0;
        else if (level[id] < 2 && ++spent[id] == (1u << level[id])) {
            ++level[id];
            spent[id] = 0;
        }
    }

    Choice pick(const Task* tasks, unsigned count, unsigned next, unsigned now, Policy policy) {
        if (policy == Policy::round_robin || policy == Policy::adaptive)
            return choose(tasks, count, next, now, policy == Policy::adaptive);
        // A periodic boost prevents low-level workers from waiting
        // indefinitely under sustained input.
        if (now - boosted >= 16) {
            *this = {};
            boosted = now;
        }
        unsigned winner = count, best = ~0u;
        for (unsigned j = 0; j < count; ++j) {
            unsigned i = (j + next) % count;
            if (!runnable(tasks[i], now)) continue;
            unsigned rank = policy == Policy::priority ? tasks[i].priority : level[i];
            if (rank < best) {
                best = rank;
                winner = i;
            }
        }
        return {winner, policy == Policy::priority ? Reason::priority : Reason::feedback};
    }
};
