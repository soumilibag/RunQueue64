#include <limine.h>
#include "policy.hpp"
#include "x86.hpp"
#include "pages.hpp"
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

PagePool pages;
using Word = unsigned long;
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
    if (frame[15] == 0) {
        shell = frame;
        tick = 0;
        active = 2;
    } else {
        out(0x20, 0x20);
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
        // Fabricate the same frame as switch.S. iretq restores RIP, CS,
        // flags, RSP and SS. Leave room for a SysV return address.
        Word* top = reinterpret_cast<Word*>(bases[i] + 4096);
        auto* frame = top - 21;
        for (int j = 0; j < 16; ++j) frame[j] = 0;
        frame[16] = Word(entries[i]);
        frame[17] = 8;
        frame[18] = 0x202;
        frame[19] = Word(top - 1);
        frame[20] = 16;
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

void execute(const char* cmd) {
    if (equal(cmd, "help")) print("mem  pages  bench  trace  halt\n");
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
