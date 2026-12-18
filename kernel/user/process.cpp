#include "kernel.hpp"
#include "frames.hpp"

namespace users {
__attribute__((used, section(".requests"))) static volatile limine_module_request modules{
    LIMINE_MODULE_REQUEST, 0, nullptr, 0, nullptr};

static bool valid(const limine_file& file) {
    if (!file.address || file.size <= 12 || file.size > 4108) return false;
    const auto* p = static_cast<const unsigned char*>(file.address);
    auto word = [](const unsigned char* b) {
        return uint32_t(b[0]) | uint32_t(b[1]) << 8 | uint32_t(b[2]) << 16 | uint32_t(b[3]) << 24;
    };
    if (p[0]!='R' || p[1]!='Q' || p[2]!='U' || p[3]!='1' || word(p+4)!=file.size-12) return false;
    uint32_t crc = ~0u;
    for (Word i = 12; i < file.size; ++i) {
        crc ^= p[i];
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0u);
    }
    return ~crc == word(p+8);
}

static const limine_file* program(const char* name) {
    auto* response = modules.response;
    for (Word i = 0; response && i < response->module_count; ++i) {
        const auto* file = response->modules[i];
        if (!file || !file->cmdline) continue;
        const char* label = file->cmdline;
        const char* expected = name;
        while (*label && *label == *expected) { ++label; ++expected; }
        if (!*label && !*expected) {
            if (valid(*file)) return file;
            print("Invalid module: "); print(name); print("\n");
            return nullptr;
        }
    }
    print("Missing module: "); print(name); print("\n");
    return nullptr;
}
struct Process : Frames {
    Word state[21];
    Word* page(unsigned i) const { return reinterpret_cast<Word*>(base + i * 4096); }
    void create(const limine_file* file, bool private_page) {
        const auto* code = static_cast<const unsigned char*>(file->address) + 12;
        auto phys = pages.physical(base);
        constexpr Word writable = (1ul << 63) | 7;
        page(0)[0] = (phys + 4096) | 7;
        page(1)[0] = (phys + 8192) | 7;
        page(2)[2] = (phys + 12288) | 7;
        page(3)[0] = (phys + 16384) | 5;
        page(3)[1] = (phys + 20480) | writable;
        page(3)[3] = (phys + 24576) | writable;
        if (private_page) page(3)[6] = (phys + 28672) | writable;
        for (unsigned i = 0; i < file->size - 12; ++i)
            reinterpret_cast<unsigned char*>(page(4))[i] = code[i];
        for (auto& reg : state) reg = 0;
        state[16] = 0x400000;
        state[17] = 0x23;
        state[18] = 0x202;
        state[19] = 0x404000;
        state[20] = 0x1b;
    }
};
enum class Stop { error, yielded, exited, fault };
struct Mailbox {
    bool full;
    Word value;
};
static Mailbox inbox[2];
static constinit Process proc[2]{};
static unsigned pid, elapsed;
static Word* caller;
static Word original;
static Stop result;
static bool rejected;
bool running;

Word* trap(Word* f) {
    Process& p = proc[pid];
    // resume arms the launch before INT 48. Only a live caller may receive a return.
    const bool launch = f[15] == 0;
    const Word privilege = f[17] & 3;
    if ((launch && (caller || privilege != 0)) ||
        (!launch && (!caller || privilege != 3))) {
        print("PANIC invalid isolation frame\n");
        for (;;) asm volatile("cli; hlt");
    }
    if (launch) {
        caller = f;
        asm volatile("mov %%cr3,%0" : "=r"(original));
        auto phys = pages.physical(p.base);
        auto* root = reinterpret_cast<Word*>((original & ~4095ul) + p.base - phys);
        // Refresh supervisor mappings while still using the kernel address space.
        for (unsigned i = 256; i < 512; ++i) p.page(0)[i] = root[i] & ~4ul;
        asm volatile("mov %0,%%cr3" :: "r"(phys) : "memory");
        return p.state;
    }
    result = Stop::error;
    if (f[15] == 1) {
        if (++elapsed < 25) return f;
        print("Guest timeout at tick "); number(elapsed); print("\n");
    }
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
    if ((f[15] & 255) == 6 && result == Stop::error) {
        print("Guest fault vector="); number((f[15] >> 8) & 255);
        print(" error="); number(f[15] >> 16); print("\n");
    }
    asm volatile("mov %0,%%cr3" :: "r"(original) : "memory");
    Word* entry = caller;
    caller = nullptr;
    return entry;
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
    const auto* client = program("client");
    const auto* server = program("server");
    if (!client || !server) return;
    if (!x86::enable_nx()) { print("Isolation requires NX\n"); return; }
    if (!proc[0].reserve_pair(pages, proc[1])) {
        print("Cannot reserve guest pages\n");
        return;
    }
    proc[0].create(client, false);
    proc[1].create(server, true);
    bool ok = resume(0) == Stop::yielded && rejected &&
              resume(1) == Stop::yielded && resume(0) == Stop::fault &&
              resume(1) == Stop::exited && !inbox[0].full && !inbox[1].full;
    bool reclaimed = true;
    for (auto& p : proc) {
        reclaimed &= p.release(pages);
        for (auto& reg : p.state) reg = 0;
    }
    inbox[0] = inbox[1] = {};
    if (!reclaimed || before != pages.remaining()) {
        print("Guest cleanup failed\n");
        return;
    }
    if (ok) {
        event("Ring 3 IPC completed, client page fault contained");
        print("Ring 3 IPC 41 -> 42 | bad buffer rejected\nclient fault contained | server exited\n");
    } else {
        event("Isolation check failed");
        print("Isolation check failed\n");
    }
}
