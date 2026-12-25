#pragma once
#include <stdint.h>

inline void out(unsigned short address, unsigned char value) {
    asm volatile("outb %0, %1" :: "a"(value), "Nd"(address));
}
inline unsigned char in(unsigned short address) {
    unsigned char value;
    asm volatile("inb %1, %0" : "=a"(value) : "Nd"(address));
    return value;
}

namespace x86 {
inline bool enable_nx() {
    uint32_t a, b, c, d;
    asm volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(0x80000001u));
    if (!(d & (1u << 20))) return false;
    constexpr uint32_t efer = 0xc0000080;
    asm volatile("rdmsr" : "=a"(a), "=d"(d) : "c"(efer));
    if (!(a & (1u << 11)))
        asm volatile("wrmsr" :: "a"(a | (1u << 11)), "d"(d), "c"(efer) : "memory");
    return true;
}

struct [[gnu::packed]] Descriptor {
    uint16_t limit;
    uintptr_t base;
};
struct [[gnu::packed]] Gate {
    uint16_t low, selector;
    uint8_t ist, flags;
    uint16_t middle;
    uint32_t high, reserved;
};
static_assert(sizeof(Gate) == 16);
extern "C" void install_tables(const Descriptor*, const Descriptor*);
extern "C" void timer(), launch(), block_task(), exit_task(), park_task(), user_call();
extern "C" void (*faults[])();

inline void init() {
    // Long-mode TSS with a ring-zero stack, a double-fault stack and no I/O permission bitmap.
    struct [[gnu::packed]] Tss {
        uint32_t reserved;
        uint64_t rsp0, rsp1, rsp2, reserved_low;
        uint64_t ist[7];
        uint8_t reserved_high[10];
        uint16_t io;
    };
    static_assert(sizeof(Tss) == 104);
    static Tss tss{};
    alignas(16) static uint8_t trap_stack[16384];
    tss.rsp0 = uintptr_t(trap_stack + sizeof(trap_stack));
    // A fault on an exhausted stack cannot push its frame there. The double
    // fault that follows switches to this stack unconditionally.
    alignas(16) static uint8_t double_fault_stack[8192];
    tss.ist[0] = uintptr_t(double_fault_stack + sizeof(double_fault_stack));
    tss.io = sizeof(tss);
    static uint64_t gdt[] = {0, 0x00af9b000000ffff, 0x00cf93000000ffff,
                             0x00cff3000000ffff, 0x00affb000000ffff, 0, 0};
    auto base = uintptr_t(&tss);
    gdt[5] = 103 | ((base & 0xffffff) << 16) | (0x89ul << 40) | ((base & 0xff000000) << 32);
    gdt[6] = base >> 32;
    static Gate idt[256];
    auto gate = [](unsigned i, void (*handler)()) {
        auto addr = reinterpret_cast<uintptr_t>(handler);
        idt[i] = {uint16_t(addr), 8, 0, 0x8e, uint16_t(addr >> 16), uint32_t(addr >> 32), 0};
    };
    for (unsigned i = 0; i < 32; ++i) gate(i, faults[i]);
    idt[8].ist = 1;
    gate(32, timer);
    gate(48, launch);
    gate(49, block_task);
    gate(50, exit_task);
    gate(51, park_task);
    gate(52, user_call);
    idt[52].flags = 0xee;
    Descriptor gd{sizeof(gdt)-1, uintptr_t(gdt)}, id{sizeof(idt)-1, uintptr_t(idt)};
    install_tables(&gd, &id);
    asm volatile("ltr %0" :: "r"(uint16_t(40)) : "memory");

    // Reserve vectors 0..31 for CPU faults. Only IRQ0 may reach this CPU.
    out(0x20, 0x11); out(0xa0, 0x11);
    out(0x21, 32);   out(0xa1, 40);
    out(0x21, 4);    out(0xa1, 2);
    out(0x21, 1);    out(0xa1, 1);
    out(0x21, 0xfe); out(0xa1, 0xff);
    constexpr unsigned divisor = 1193182 / 100;
    out(0x43, 0x36);
    out(0x40, divisor & 255);
    out(0x40, divisor >> 8);
}
}
