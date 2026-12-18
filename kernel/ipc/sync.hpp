#pragma once
#include "../scheduler/jobs.hpp"

#include "../arch/interrupt_guard.hpp"

class WaitQueue {
    // Each of the eight jobs can be parked on at most one queue at a time.
    unsigned ids[8]{}, head = 0, size = 0;
    Word batch = 0;
public:
    // Numeric IDs are reused. Invalidate abandoned waiters before touching
    // a synchronization object in a fresh batch, even on the signal path.
    bool begin(Jobs& jobs) {
        if (batch == jobs.generation()) return false;
        batch = jobs.generation();
        head = size = waits = 0;
        return true;
    }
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
    unsigned initial;
    unsigned permits;
    WaitQueue queue;
public:
    constexpr explicit Semaphore(unsigned value) : initial(value), permits(value) {}
    unsigned waits() const { return queue.waits; }
    void wait(Jobs& jobs) {
        InterruptGuard guard;
        if (queue.begin(jobs)) permits = initial;
        if (permits) --permits;
        else queue.block(jobs);
    }
    void signal(Jobs& jobs) {
        InterruptGuard guard;
        if (queue.begin(jobs)) permits = initial;
        // Hand a permit to the oldest waiter so a newcomer cannot steal it.
        while (!queue.empty()) if (jobs.wake(queue.pop())) return;
        ++permits;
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
        if (queue.begin(jobs)) owner = none;
        if (owner == jobs.self()) return false;
        if (owner == none) owner = jobs.self();
        else queue.block(jobs);
        if (owner != jobs.self()) return false;
        jobs.acquired();
        return true;
    }
    bool unlock(Jobs& jobs) {
        InterruptGuard guard;
        if (queue.begin(jobs)) owner = none;
        if (owner != jobs.self()) return false;
        jobs.released();
        owner = none;
        while (!queue.empty()) {
            unsigned id = queue.pop();
            if (jobs.wake(id)) {
                owner = id;
                break;
            }
        }
        return true;
    }
};
