#include "kernel.hpp"

struct Symbol { Word address; const char* name; };
extern "C" Symbol names_begin[], names_end[];

void hex(Word value) {
    print("0x");
    for (int shift = 60; shift >= 0; shift -= 4) put("0123456789abcdef"[(value >> shift) & 15]);
}

static void symbol(Word pc) {
    hex(pc);
    const Symbol* match = nullptr;
    for (auto* s = names_begin; s < names_end && s->address <= pc; ++s) match = s;
    if (match) {
        print(" "); print(match->name);
        print("+"); number(pc - match->address);
    }
    print("\n");
}

void stack_trace(Word fp) {
    // Only follow aligned, increasing links inside the current stack page.
    Word end = (fp | 4095ul) + 1;
    for (unsigned depth = 0; depth < 8 && fp && !(fp & 7) && fp + 16 <= end; ++depth) {
        auto* link = reinterpret_cast<Word*>(fp);
        symbol(link[1] - 1);
        if (link[0] <= fp || link[0] >= end) break;
        fp = link[0];
    }
}

extern "C" [[noreturn]] void panic(const Word* frame) {
    print("\nPANIC vector="); number(frame[7]);
    print(" error="); hex(frame[8]); print("\nRIP "); symbol(frame[9]);
    const char* labels[] = {"RBP", "RSI", "RDI", "RDX", "RCX", "RBX", "RAX"};
    for (unsigned i = 0; i < 7; ++i) {
        print(labels[i]); print(" "); hex(frame[i]); print("\n");
    }
    Word cr2, cr3;
    asm volatile("mov %%cr2,%0; mov %%cr3,%1" : "=r"(cr2), "=r"(cr3));
    print("CR2 "); hex(cr2); print(" CR3 "); hex(cr3); print("\n");
    print("RSP "); hex(frame[12]); print(" FLAGS "); hex(frame[11]); print("\n");
    // A corrupted frame pointer must never lead us into another page.
    if ((frame[0] >> 12) == (Word(frame) >> 12)) stack_trace(frame[0]);
    screen::view(2);
    for (;;) asm volatile("hlt");
}
