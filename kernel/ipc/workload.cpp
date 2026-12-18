#include "kernel.hpp"
#include "pipeline.hpp"
bool run_four(void (*entry)(unsigned)) {
    unsigned before = heap.available();
    unsigned count = 0;
    while (count < 4 && jobs.spawn(heap, pages, entry)) ++count;
    bool completed = count == 4 && jobs.run();
    return jobs.reap(heap, pages) && completed && heap.available() == before;
}

struct LockTest {
    Mutex lock;
    Semaphore ready{0};
    unsigned acquired = 0, arrivals = 0;
    unsigned order[3]{};
    bool valid = true;
};
constinit LockTest lock_test{};
constinit Pipeline pipeline(1);

void contend(unsigned id) {
    auto& test = lock_test;
    if (id == 0) {
        if (!test.lock.lock(jobs) || test.lock.lock(jobs)) return;
        for (unsigned i = 0; i < 3; ++i) test.ready.signal(jobs);
        // Keep ownership until all three contenders have actually parked.
        // A fixed delay can expire early on a heavily loaded host.
        while (test.arrivals < 3) Jobs::sleep(1);
    } else {
        test.ready.wait(jobs);
        // Make the recorded arrival order identical to the enqueue order.
        InterruptGuard guard;
        test.order[test.arrivals++] = id;
        if (test.lock.unlock(jobs) || !test.lock.lock(jobs) ||
            !test.acquired || test.order[test.acquired - 1] != id) {
            test.valid = false;
            return;
        }
    }
    ++test.acquired;
    if (!test.lock.unlock(jobs)) test.valid = false;
}

namespace {
Mutex shared_lock;
Semaphore gate{0};
volatile unsigned completed;

bool recovery_test() {
    const auto frames = pages.remaining();
    const auto bytes = heap.available();
    // Run two batches that must abort, then reuse the same queue and mutex.
    auto aborts = [](void (*entry)(unsigned)) {
        bool ok = jobs.spawn(heap, pages, entry) && jobs.spawn(heap, pages, entry);
        ok = ok && !jobs.run() && !jobs.run();
        return jobs.reap(heap, pages) && ok && !jobs.wake(0) && !jobs.wake(8);
    };
    if (!aborts([](unsigned) { gate.wait(jobs); })) return false;
    if (!aborts([](unsigned) {
        if (shared_lock.lock(jobs)) Jobs::sleep(1);
    })) return false;

    completed = 0;
    bool ok = run_four([](unsigned id) {
        if (id == 0) {
            for (unsigned i = 1; i < 4; ++i) gate.signal(jobs);
        } else gate.wait(jobs);
        if (shared_lock.lock(jobs)) {
            completed = completed + 1;
            shared_lock.unlock(jobs);
        }
    });
    return ok && completed == 4 && frames == pages.remaining() && bytes == heap.available();
}
}

void sync_test() {
    if (!recovery_test()) {
        print("Batch recovery failed\n");
        return;
    }
    print("Batch recovery verified\n");
    // The interrupt dispatch path changes stacks. Keep the shared workload
    // in kernel storage and reset it only after the last batch is reaped.
    auto& test = *new (&lock_test) LockTest{};
    bool ok = run_four(contend);
    if (!ok || !test.valid || test.acquired != 4 || test.lock.waits() != 3) {
        print("Mutex check failed\n");
        return;
    }
    print("Mutex ownership and handoff verified\n");
    for (unsigned slots = 1; slots <= 8; slots *= 8) {
        auto& batch = *new (&pipeline) Pipeline(slots);
        ok = run_four([](unsigned id) { pipeline.work(jobs, id); });
        print("capacity="); number(slots);
        print(" full_waits="); number(batch.full_waits());
        print(" empty_waits="); number(batch.empty_waits());
        print(ok && batch.passed() ? " verified=1000\n" : " failed\n");
    }
}
