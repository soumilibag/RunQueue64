#pragma once
#include "../memory/pages.hpp"
#include "../memory/stacks.hpp"
#include "../memory/heap.hpp"
#include "policy.hpp"
#include <new>

using Word = unsigned long;

inline Word* initial_stack(Word base, void (*entry)()) {
    // Match switch.S and leave a dummy return slot for the SysV ABI.
    auto* top = reinterpret_cast<Word*>(base + 4096);
    auto* frame = top - 21;
    for (int j = 0; j < 16; ++j) frame[j] = 0;
    frame[16] = Word(entry);
    frame[17] = 8;
    frame[18] = 0x202;
    frame[19] = Word(top - 1);
    frame[20] = 16;
    return frame;
}

class Jobs {
public:
    struct Stats { unsigned wakes = 0, wake_wait = 0, max_wait = 0; };
private:
    struct Job {
        Word page;
        unsigned id;
        void (*entry)(unsigned);
        unsigned sleeps = 0;
        unsigned locks = 0;
        bool done = false;
        Stats stats{};
    };
    Job* list[max_tasks]{};
    // Scheduling state lives apart from the heap records so every policy
    // sees the same task layout as the timer experiment.
    Task tasks[max_tasks]{};
    PolicyQueue queues{};
    unsigned count = 0, current = 0, remaining = 0;
    Word* caller = nullptr;
    alignas(16) unsigned char idle_page[4096]{};
    Word* idle_stack = nullptr;
    Word batch = 0;
    bool started = false;

    [[noreturn]] static void idle() {
        for (;;) asm volatile("hlt");
    }
    [[noreturn]] static void start(Job* job) {
        job->entry(job->id);
        asm volatile("int $50" ::: "memory");
        __builtin_unreachable();
    }
public:
    unsigned ticks = 0;
    bool running = false;
    Policy policy = Policy::round_robin;

    static void sleep(unsigned delay) {
        asm volatile("int $49" :: "D"(delay) : "memory");
    }
    static void sleeper(unsigned id) {
        for (unsigned i = 0; i < 3; ++i) sleep(id + 1);
    }
    unsigned self() const { return current; }
    Word generation() const { return batch; }
    const Stats& stats(unsigned id) const { return list[id]->stats; }
    // Full ticks charged to a job. The timer changes this behind its back.
    unsigned slices(unsigned id) const {
        return static_cast<const volatile unsigned&>(tasks[id].runs);
    }
    void acquired() { ++list[current]->locks; }
    void released() { --list[current]->locks; }
    // Wait-queue callers mask interrupts before publishing the waiter.
    void park() { asm volatile("int $51" ::: "memory"); }
    bool wake(unsigned id) {
        if (!running || id >= max_tasks || id >= count || !list[id] || list[id]->done || !tasks[id].parked)
            return false;
        tasks[id].parked = false;
        tasks[id].ready_at = ticks;
        tasks[id].woke = true;
        return true;
    }

    bool spawn(Heap& heap, PagePool& pages, void (*entry)(unsigned) = sleeper,
               unsigned priority = 1) {
        if (count == max_tasks || started || !entry) return false;
        void* storage = heap.take(sizeof(Job));
        if (!storage) return false;
        auto page = stacks::take(pages);
        if (!page) {
            heap.release(storage);
            return false;
        }
        auto* stack = initial_stack(page, reinterpret_cast<void(*)()>(start));
        Job* job = new (storage) Job{page, count, entry};
        stack[10] = Word(job); // Saved RDI is the first function argument.
        tasks[count] = {stack, 0, 0, 0, false, priority, false};
        list[count++] = job;
        return true;
    }

    Word* schedule(Word* frame) {
        const Word cause = frame[15];
        if (!cause) {
            caller = frame;
            current = count;
            ticks = 0;
            remaining = count;
            queues = {};
            idle_stack = initial_stack(Word(idle_page), idle);
        } else {
            if (cause == 1) ++ticks;
            if (current == count) idle_stack = frame;
            else {
                Job& job = *list[current];
                Task& task = tasks[current];
                task.stack = frame;
                if (cause == 1) {
                    task.ready_at = ticks;
                    task.woke = false;
                    ++task.runs;
                    queues.charge(current, false);
                } else if (cause == 2) {
                    const unsigned delay = unsigned(frame[10]);
                    task.ready_at = ticks + delay;
                    task.woke = delay != 0;
                    ++job.sleeps;
                    if (delay) queues.charge(current, true);
                } else if (cause == 3) {
                    // Abandon the batch rather than expose partially updated data.
                    if (job.locks) return caller;
                    job.done = task.parked = true;
                    if (!--remaining) return caller;
                } else if (cause == 4) {
                    task.parked = true;
                    queues.charge(current, true);
                }
            }
        }
        const unsigned next = current == count ? 0 : (current + 1) % count;
        const auto choice = queues.pick(tasks, count, next, ticks, policy);
        if (choice.index < count) {
            current = choice.index;
            const Task& task = tasks[current];
            auto& stats = list[current]->stats;
            const unsigned waited = ticks - task.ready_at;
            if (waited > stats.max_wait) stats.max_wait = waited;
            if (task.woke) {
                ++stats.wakes;
                stats.wake_wait += waited;
            }
            return task.stack;
        }
        // Without a pending timer wake, every remaining task is parked.
        bool sleeping = false;
        for (unsigned i = 0; i < count; ++i)
            if (!tasks[i].parked) sleeping = true;
        if (!sleeping) return caller;
        current = count;
        return idle_stack;
    }

    bool run() {
        if (!count || started) return false;
        started = true;
        ++batch;
        running = true;
        asm volatile("int $48" ::: "memory");
        running = false;
        for (unsigned i = 0; i < count; ++i) {
            if (!list[i]->done) return false;
            if (list[i]->entry == sleeper && list[i]->sleeps != 3) return false;
        }
        return list[0]->entry != sleeper || ticks >= 3 * count;
    }

    bool reap(Heap& heap, PagePool& pages) {
        if (running) return false;
        // Interrupt entry still uses the outgoing stack. Only the resumed
        // shell can safely release the final worker's page.
        bool ok = true;
        while (count) {
            auto* job = list[--count];
            list[count] = nullptr;
            ok &= stacks::release(pages, job->page);
            job->~Job();
            ok &= heap.release(job);
        }
        started = false;
        return ok;
    }
};
