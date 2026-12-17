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
extern "C" void timer(), launch(), block_task(), exit_task(), park_task();
extern "C" void (*faults[])();

inline void init() {
    static const uint64_t gdt[] = {0, 0x00af9b000000ffff, 0x00cf93000000ffff};
    static Gate idt[256];
    auto gate = [](unsigned i, void (*handler)()) {
        auto addr = reinterpret_cast<uintptr_t>(handler);
        idt[i] = {uint16_t(addr), 8, 0, 0x8e, uint16_t(addr >> 16), uint32_t(addr >> 32), 0};
    };
    for (unsigned i = 0; i < 32; ++i) gate(i, faults[i]);
    gate(32, timer);
    gate(48, launch);
    gate(49, block_task);
    gate(50, exit_task);
    gate(51, park_task);
    Descriptor gd{sizeof(gdt)-1, uintptr_t(gdt)}, id{sizeof(idt)-1, uintptr_t(idt)};
    install_tables(&gd, &id);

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
