#pragma once
#include "../scheduler/jobs.hpp"

// Single CPU only. A parked job resumes with IF clear, then restores its
// original flags. Other jobs run with their own saved interrupt state.
class InterruptGuard {
    Word flags;
public:
    InterruptGuard() { asm volatile("pushfq; pop %0; cli" : "=r"(flags) :: "memory"); }
    ~InterruptGuard() { asm volatile("push %0; popfq" :: "r"(flags) : "memory", "cc"); }
};

class WaitQueue {
    // Each of the eight jobs can be parked on at most one queue at a time.
    unsigned ids[8]{}, head = 0, size = 0;
public:
    unsigned waits = 0;
    bool empty() const { return size == 0; }
    void block(Jobs& jobs) {
        ids[(head + size++) % 8] = jobs.self();
        ++waits;
        jobs.park();
    }
    unsigned pop() {
        unsigned id = ids[head];
        head = (head + 1) % 8;
        --size;
        return id;
    }
};

class Semaphore {
    unsigned permits;
    WaitQueue queue;
public:
    constexpr explicit Semaphore(unsigned initial) : permits(initial) {}
    unsigned waits() const { return queue.waits; }
    void wait(Jobs& jobs) {
        InterruptGuard guard;
        if (permits) --permits;
        else queue.block(jobs);
    }
    void signal(Jobs& jobs) {
        InterruptGuard guard;
        // Hand a permit to the oldest waiter so a newcomer cannot steal it.
        if (queue.empty()) ++permits;
        else jobs.wake(queue.pop());
    }
};

class Mutex {
    static constexpr unsigned none = ~0u;
    unsigned owner = none;
    WaitQueue queue;
public:
    unsigned waits() const { return queue.waits; }
    bool lock(Jobs& jobs) {
        InterruptGuard guard;
        if (owner == jobs.self()) return false;
        if (owner == none) owner = jobs.self();
        else queue.block(jobs);
        return owner == jobs.self();
    }
    bool unlock(Jobs& jobs) {
        InterruptGuard guard;
        if (owner != jobs.self()) return false;
        if (queue.empty()) owner = none;
        else {
            owner = queue.pop();
            jobs.wake(owner);
        }
        return true;
    }
};
