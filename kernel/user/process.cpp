#include "kernel.hpp"

namespace users {
extern "C" const unsigned char client[], client_end[], server[], server_end[];
struct Process {
    Word base, state[21];
    Word* page(unsigned i) const { return reinterpret_cast<Word*>(base + i * 4096); }
    bool create(const unsigned char* code, const unsigned char* end, bool private_page) {
        if (Word(end) - Word(code) > 4096) return false;
        base = pages.take(8, 1, true);
        if (!base) return false;
        auto phys = pages.physical(base);
        Word cr3;
        asm volatile("mov %%cr3,%0" : "=r"(cr3));
        auto* root = reinterpret_cast<Word*>((cr3 & ~4095ul) + base - phys);
        // Share only the supervisor half. Each guest owns the entire low half.
        for (unsigned i = 256; i < 512; ++i) page(0)[i] = root[i] & ~4ul;
        page(0)[0] = (phys + 4096) | 7;
        page(1)[0] = (phys + 8192) | 7;
        page(2)[2] = (phys + 12288) | 7;
        page(3)[0] = (phys + 16384) | 5;
        page(3)[1] = (phys + 20480) | 7;
        page(3)[3] = (phys + 24576) | 7;
        if (private_page) page(3)[6] = (phys + 28672) | 7;
        for (unsigned i = 0; i < Word(end)-Word(code); ++i)
            reinterpret_cast<unsigned char*>(page(4))[i] = code[i];
        for (auto& reg : state) reg = 0;
        state[16] = 0x400000;
        state[17] = 0x23;
        state[18] = 0x202;
        state[19] = 0x404000;
        state[20] = 0x1b;
        return true;
    }
};
enum class Stop { error, yielded, exited, fault };
struct Mailbox {
    bool full;
    Word value;
};
static Mailbox inbox[2];
static Process proc[2];
static unsigned pid, elapsed;
static Word* caller;
static Word original;
static Stop result;
static bool rejected;
bool running;

Word* trap(Word* f) {
    Process& p = proc[pid];
    if (!f[15]) {
        caller = f;
        asm volatile("mov %%cr3,%0" : "=r"(original));
        asm volatile("mov %0,%%cr3" :: "r"(pages.physical(p.base)) : "memory");
        return p.state;
    }
    result = Stop::error;
    if (f[15] == 1 && ++elapsed < 25) return f;
    if (f[15] == 5) {
        Word& op = f[14];
        if (op == 1 || op == 2) {
            // Only aligned words wholly inside the data page are valid.
            Word addr = f[10];
            if (addr < 0x401000 || addr > 0x401ff8 || (addr & 7)) {
                rejected = true;
                op = ~0ul;
                return f;
            }
            Word& data = p.page(5)[(addr - 0x401000) / 8];
            auto& box = inbox[op == 1 ? 1 - pid : pid];
            if (box.full == (op == 1)) op = ~0ul;
            else {
                if (op == 1) box.value = data;
                else data = box.value;
                box.full = op == 1;
                op = 0;
            }
            return f;
        }
        if (op == 0) result = Stop::exited;
        if (op == 3) {
            for (unsigned i = 0; i < 21; ++i) p.state[i] = f[i];
            result = Stop::yielded;
        }
    } else if (f[15] == ((4ul << 16) | (14 << 8) | 6)) {
        Word address;
        asm volatile("mov %%cr2,%0" : "=r"(address));
        if (address == 0x406000) result = Stop::fault;
    }
    asm volatile("mov %0,%%cr3" :: "r"(original) : "memory");
    return caller;
}

static Stop resume(unsigned id) {
    pid = id;
    elapsed = 0;
    running = true;
    asm volatile("int $48" ::: "memory");
    running = false;
    return result;
}
}

void isolate() {
    using namespace users;
    auto before = pages.remaining();
    rejected = false;
    inbox[0] = inbox[1] = {};
    bool ok = proc[0].create(client, client_end, false) &&
              proc[1].create(server, server_end, true) &&
              resume(0) == Stop::yielded && rejected &&
              resume(1) == Stop::yielded && resume(0) == Stop::fault &&
              resume(1) == Stop::exited && !inbox[0].full && !inbox[1].full;
    for (auto& p : proc) {
        if (p.base) ok &= pages.release(p.base, 8);
        p.base = 0;
    }
    if (ok && before == pages.remaining()) {
        event("Ring 3 IPC completed, client page fault contained");
        print("Ring 3 IPC 41 -> 42 | bad buffer rejected\nclient fault contained | server exited\n");
    } else {
        event("Isolation check failed");
        print("Isolation check failed\n");
    }
}
