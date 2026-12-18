#pragma once
#include "../memory/pages.hpp"
#include "../memory/heap.hpp"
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
    struct Job {
        Word page;
        Word* stack;
        unsigned id;
        void (*entry)(unsigned);
        unsigned wake = 0;
        unsigned sleeps = 0;
        unsigned locks = 0;
        bool done = false;
        bool blocked = false;
    };
    Job* list[8]{};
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

    static void sleep(unsigned delay) {
        asm volatile("int $49" :: "D"(delay) : "memory");
    }
    static void sleeper(unsigned id) {
        for (unsigned i = 0; i < 3; ++i) sleep(id + 1);
    }
    unsigned self() const { return current; }
    Word generation() const { return batch; }
    void acquired() { ++list[current]->locks; }
    void released() { --list[current]->locks; }
    // Wait-queue callers mask interrupts before publishing the waiter.
    void park() { asm volatile("int $51" ::: "memory"); }
    bool wake(unsigned id) {
        if (!running || id >= 8 || id >= count || !list[id] || list[id]->done || !list[id]->blocked)
            return false;
        list[id]->blocked = false;
        return true;
    }

    bool spawn(Heap& heap, PagePool& pages, void (*entry)(unsigned) = sleeper) {
        if (count == 8 || started || !entry) return false;
        void* storage = heap.take(sizeof(Job));
        if (!storage) return false;
        auto page = pages.take();
        if (!page) {
            heap.release(storage);
            return false;
        }
        auto* stack = initial_stack(page, reinterpret_cast<void(*)()>(start));
        Job* job = new (storage) Job{page, stack, count, entry};
        stack[10] = Word(job); // Saved RDI is the first function argument.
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
            idle_stack = initial_stack(Word(idle_page), idle);
        } else {
            if (cause == 1) ++ticks;
            if (current == count) idle_stack = frame;
            else {
                Job& job = *list[current];
                job.stack = frame;
                if (cause == 2) {
                    job.wake = ticks + unsigned(frame[10]);
                    ++job.sleeps;
                } else if (cause == 3) {
                    // Abandon the batch rather than expose partially updated data.
                    if (job.locks) return caller;
                    job.done = true;
                    if (!--remaining) return caller;
                } else if (cause == 4) {
                    job.blocked = true;
                }
            }
        }
        if (current == count) current = count - 1;
        for (unsigned n = 0; n < count; ++n) {
            current = (current + 1) % count;
            Job& job = *list[current];
            if (!job.done && !job.blocked && job.wake <= ticks) return job.stack;
        }
        // Without a pending timer wake, every remaining task is parked.
        bool sleeping = false;
        for (unsigned i = 0; i < count; ++i)
            if (!list[i]->done && !list[i]->blocked) sleeping = true;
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
            ok &= pages.release(job->page);
            job->~Job();
            ok &= heap.release(job);
        }
        started = false;
        return ok;
    }
};
