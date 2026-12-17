#include <limine.h>
#include "policy.hpp"
#include "x86.hpp"
#include "jobs.hpp"
#include "pipeline.hpp"
#include "latency.hpp"
__attribute__((used, section(".requests"))) static volatile limine_hhdm_request hhdm{
    LIMINE_HHDM_REQUEST, 0, nullptr};

__attribute__((used, section(".begin"))) static volatile LIMINE_REQUESTS_START_MARKER
__attribute__((used, section(".requests"))) static volatile LIMINE_BASE_REVISION(3)
__attribute__((used, section(".requests"))) static volatile limine_memmap_request memory{
    LIMINE_MEMMAP_REQUEST, 0, nullptr};
__attribute__((used, section(".end"))) static volatile LIMINE_REQUESTS_END_MARKER

namespace {
constexpr unsigned port = 0x3f8;
void put(char c) {
    while (!(in(port + 5) & 32)) asm volatile("pause");
    out(port, c);
}
void print(const char* s) {
    while (*s) {
        if (*s == '\n') put('\r');
        put(*s++);
    }
}
void number(unsigned long n) {
    if (n >= 10) number(n / 10);
    put('0' + n % 10);
}
bool equal(const char* a, const char* b) {
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}


extern "C" [[noreturn]] void panic(unsigned long vector, unsigned long code, unsigned long rip) {
    print("\nPANIC vector="); number(vector);
    print(" error="); number(code); print(" rip=0x");
    for (int shift = 60; shift >= 0; shift -= 4) put("0123456789abcdef"[(rip >> shift) & 15]);
    print("\n");
    for (;;) asm volatile("hlt");
}

constinit PagePool pages{};
constinit Heap heap{};
constinit Jobs jobs{};
Word* shell;
Task tasks[3];
unsigned active, tick;
bool adaptive;
constexpr unsigned duration = 60;
constexpr const char* names[] = {"cpu-a", "cpu-b", "input"};
volatile Word counters[3];
struct Event {
    unsigned task, waited;
    Reason reason;
};
Event events[duration];

template<unsigned id> [[noreturn]] void worker() {
    // No yield path. Only the hardware timer can return control to the shell.
    for (;;) counters[id] = counters[id] + 1;
}

extern "C" Word* dispatch(Word* frame) {
    if (frame[15] == 1) out(0x20, 0x20);
    if (jobs.running) return jobs.schedule(frame);
    if (frame[15] == 0) {
        shell = frame;
        tick = 0;
        active = 2;
    } else {
        auto& last = tasks[active];
        last.stack = frame;
        ++last.runs;
        ++tick;
        // One synthetic input request at ticks 1,5,9,... under both policies.
        last.ready_at = active == 2 ? last.ready_at + 4 : tick;
        if (tick == duration) return shell;
    }
    auto choice = choose(tasks, (active + 1) % 3, tick, adaptive);
    active = choice.index;
    auto& task = tasks[active];
    unsigned waited = tick - task.ready_at;
    if (waited > task.max_wait) task.max_wait = waited;
    events[tick] = {active, waited, choice.reason};
    return task.stack;
}

void experiment(bool adapt, bool trace) {
    print(adapt ? "Adaptive\n" : "Round robin\n");
    adaptive = adapt;
    Word bases[3];
    void (*entries[])() = {worker<0>, worker<1>, worker<2>};
    for (unsigned i = 0; i < 3; ++i) {
        bases[i] = pages.take();
        if (!bases[i]) {
            while (i) pages.release(bases[--i]);
            print("No stack pages\n");
            return;
        }
        counters[i] = 0;
        auto* frame = initial_stack(bases[i], entries[i]);
        tasks[i] = {frame, unsigned(i == 2), 0, 0, i == 2};
    }
    asm volatile("int $48" ::: "memory");
    // Keep serial output off the timer path so tracing cannot slow a slice.
    unsigned wake_wait = 0;
    for (unsigned i = 0; i < duration; ++i) {
        auto e = events[i];
        if (e.task == 2) wake_wait += e.waited;
        if (trace && i < 12) {
            number(i); print("  "); print(names[e.task]);
            print(e.reason == Reason::aging ? "  aging" :
                  e.reason == Reason::wakeup ? "  wakeup" :
                  e.reason == Reason::longest_wait ? "  longest-wait" : "  rotation");
            print("  waited="); number(e.waited); print("\n");
        }
    }
    print("input wake wait: "); number(wake_wait);
    print(" ticks over "); number(tasks[2].runs); print(" wakes\n");
    for (unsigned i = 0; i < 3; ++i) {
        print(names[i]); print(" runs="); number(tasks[i].runs);
        print(" max_wait="); number(tasks[i].max_wait);
        print(" iterations="); number(counters[i]); print("\n");
        if (!pages.release(bases[i])) print("Page release failed\n");
    }
}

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

void sync_test() {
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

void execute(const char* cmd) {
    if (equal(cmd, "help")) print("mem  pages  heap  jobs 1..8  sync  latency  bench  trace  halt\n");
    else if (equal(cmd, "latency")) latency();
    else if (equal(cmd, "sync")) sync_test();
    else if (equal(cmd, "heap")) {
        number(heap.available()); print(" bytes free in kernel heap\n");
    } else if (cmd[0]=='j' && cmd[1]=='o' && cmd[2]=='b' && cmd[3]=='s' && cmd[4]==' ') {
        if (cmd[5] < '1' || cmd[5] > '8' || cmd[6]) {
            print("Usage: jobs 1..8\n");
            return;
        }
        unsigned count = cmd[5] - '0';
        unsigned before = heap.available();
        unsigned spawned = 0;
        while (spawned < count && jobs.spawn(heap, pages)) ++spawned;
        number(before - heap.available()); print(" heap bytes allocated\n");
        bool done = spawned == count && jobs.run();
        if (!jobs.reap(heap, pages) || !done || heap.available() != before) {
            print("Task lifecycle check failed\n");
            return;
        }
        number(count); print(" exited, "); number(count * 3);
        print(" sleeps, "); number(jobs.ticks); print(" ticks, resources reclaimed\n");
    }
    else if (equal(cmd, "pages")) print(pages.check() ? "64 pages verified\n" : "Pool check failed\n");
    else if (equal(cmd, "mem")) {
        unsigned long bytes = 0;
        auto* map = memory.response;
        if (!map) { print("No memory map\n"); return; }
        for (unsigned i = 0; i < map->entry_count; ++i)
            if (map->entries[i]->type == LIMINE_MEMMAP_USABLE) bytes += map->entries[i]->length;
        number(bytes / 1024); print(" KiB usable at boot\n");
    } else if (equal(cmd, "bench")) {
        print("60 timer ticks per policy | PIT 100 Hz\n");
        experiment(false, false);
        experiment(true, false);
    } else if (equal(cmd, "trace")) experiment(true, true);
    else if (equal(cmd, "halt")) {
        print("Halted\n");
        out(0xf4, 0x10); // QEMU test exit device, if attached.
        for (;;) asm volatile("hlt");
    } else if (*cmd) print("Unknown command. Try help.\n");
}
}

extern "C" [[noreturn]] void start() {
    asm volatile("cli");
    out(port + 1, 0);
    out(port + 3, 0x80); // Access the divisor for 115200 baud.
    out(port, 1);
    out(port + 1, 0);
    out(port + 3, 3);
    out(port + 2, 7);
    if (!LIMINE_BASE_REVISION_SUPPORTED) {
        print("Unsupported boot protocol\n");
        for (;;) asm volatile("hlt");
    }
    x86::init();
    if (!memory.response || !hhdm.response || !pages.init(*memory.response, hhdm.response->offset)) {
        print("Cannot initialize stack pool\n");
        for (;;) asm volatile("hlt");
    }
    print("\033[96mRunQueue64\033[0m  /  x86_64  /  preemptive lab\nType help for commands.\n");
    char line[64];
    unsigned used = 0;
    print("rq> ");
    for (;;) {
        if (!(in(port + 5) & 1)) { asm volatile("pause"); continue; }
        char c = in(port);
        if (c == '\r' || c == '\n') {
            line[used] = 0;
            print("\n");
            execute(line);
            used = 0;
            print("rq> ");
        } else if ((c == 8 || c == 127) && used) {
            --used;
            print("\b \b");
        } else if (c >= 32 && c < 127 && used < sizeof(line) - 1) {
            line[used++] = c;
            put(c);
        }
    }
}
