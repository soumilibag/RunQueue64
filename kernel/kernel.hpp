#pragma once
#include "arch/x86.hpp"
#include "scheduler/jobs.hpp"
#include "scheduler/policy.hpp"

extern PagePool pages;
extern Heap heap;
extern Jobs jobs;
struct Event {
    unsigned task, waited;
    Reason reason;
};
void experiment(bool adapt, bool trace, bool quiet = false);
void capture(Policy, bool trace, bool quiet);
void latency();
void mixed(unsigned count);
void sync_test();
void isolate();
namespace users {
    extern bool running;
    Word* trap(Word*);
}
void show_log();
void stack_trace(Word);
void event(const char* message);
void print(const char*);
void put(char);
void number(unsigned long);
void hex(Word);
int read_key();
[[noreturn]] void shell_loop();
namespace screen {
    void init(limine_framebuffer*);
    void record(bool, const Event*);
    void view(unsigned);
    void action(int);
    void prompt(const char*, unsigned);
    void log(char);

}
