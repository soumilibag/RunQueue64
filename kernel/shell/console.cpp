#include "kernel.hpp"
constexpr unsigned port = 0x3f8;
void put(char c) {
    while (!(in(port + 5) & 32)) asm volatile("pause");
    out(port, c);
    screen::log(c);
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


void execute(const char* cmd) {
    if (equal(cmd, "help")) print("home compare console log stack break isolate mem pages heap jobs 1..8\nmix 2..8 policy [rr adaptive priority mlfq]\nsync latency bench trace priority mlfq halt\n");
    else if (equal(cmd, "break")) asm volatile("int3" ::: "memory");
    else if (equal(cmd, "priority")) capture(Policy::priority, true, false);
    else if (equal(cmd, "mlfq")) capture(Policy::mlfq, true, false);
    else if (equal(cmd, "stack")) stack_trace(Word(__builtin_frame_address(0)));
    else if (equal(cmd, "isolate")) isolate();
    else if (equal(cmd, "log")) show_log();
    else if (equal(cmd, "home")) screen::view(0);
    else if (equal(cmd, "compare")) screen::view(1);
    else if (equal(cmd, "console")) screen::view(2);
    else if (equal(cmd, "latency")) latency();
    else if (equal(cmd, "sync")) sync_test();
    else if (cmd[0]=='m' && cmd[1]=='i' && cmd[2]=='x' && cmd[3]==' ') {
        if (cmd[4] < '2' || cmd[4] > '8' || cmd[5]) print("Usage: mix 2..8\n");
        else mixed(cmd[4] - '0');
    }
    else if (equal(cmd, "policy") || equal(cmd, "policy rr") || equal(cmd, "policy adaptive") ||
             equal(cmd, "policy priority") || equal(cmd, "policy mlfq")) {
        if (cmd[6]) jobs.policy = cmd[7]=='r' ? Policy::round_robin : cmd[7]=='a' ? Policy::adaptive :
                                  cmd[7]=='p' ? Policy::priority : Policy::mlfq;
        print("Job policy: "); print(policy_names[unsigned(jobs.policy)]); print("\n");
    }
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
        number(pages.capacity() * 4); print(" KiB usable at boot after metadata\n");
        number(pages.remaining()); print(" frames free\n");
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

[[noreturn]] void shell_loop() {
    char line[64];
    unsigned used = 0;
    print("rq> ");
    for (;;) {
        int key = read_key();
        if (key < 0) { asm volatile("pause"); continue; }
        if (key >= 128) { screen::action(key); screen::prompt(line, used); continue; }
        char c = char(key);
        if (c == '\r' || c == '\n') {
            line[used] = 0;
            print("\n");
            if (*line) {
                if (!equal(line,"home") && !equal(line,"compare")) screen::view(2);
                execute(line);
            }
            used = 0;
            print("rq> ");
        } else if ((c == 8 || c == 127) && used) {
            --used;
            print("\b \b");
        } else if (c >= 32 && c < 127 && used < sizeof(line) - 1) {
            line[used++] = c;
            put(c);
        }
        screen::prompt(line, used);
    }
}
