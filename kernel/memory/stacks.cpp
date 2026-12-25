#include "stacks.hpp"
#include "../arch/x86.hpp"

namespace stacks {
namespace {
__attribute__((used, section(".requests"))) volatile limine_kernel_address_request location{
    LIMINE_KERNEL_ADDRESS_REQUEST, 0, nullptr};
constexpr uintptr_t page = 4096, stride = 2 * page;
constexpr uint64_t present = 1, writable = 2;
// Page directory pointer, directory and table for the window.
alignas(4096) constinit uint64_t tables[3][512]{};
constinit uintptr_t window = 0;
constinit uint64_t no_execute = 0;

uint64_t& entry(unsigned slot) { return tables[2][slot * 2 + 1]; }
void flush(uintptr_t address) {
    asm volatile("invlpg (%0)" :: "r"(address) : "memory");
}
}

bool init(uintptr_t direct_map) {
    if (window || !location.response) return false;
    auto physical = [](const void* p) {
        return uintptr_t(p) - location.response->virtual_base + location.response->physical_base;
    };
    uintptr_t cr3;
    asm volatile("mov %%cr3,%0" : "=r"(cr3));
    auto* root = reinterpret_cast<volatile uint64_t*>((cr3 & ~(page - 1)) + direct_map);
    // Claim an unused upper-half entry. Guest address spaces copy this half.
    unsigned index = 510;
    while (index > 256 && root[index]) --index;
    if (index == 256) return false;
    if (x86::enable_nx()) no_execute = 1ull << 63;
    tables[0][0] = physical(tables[1]) | present | writable;
    tables[1][0] = physical(tables[2]) | present | writable;
    root[index] = physical(tables[0]) | present | writable;
    window = 0xffff000000000000 | uintptr_t(index) << 39;
    return true;
}

uintptr_t take(PagePool& pool) {
    InterruptGuard guard;
    for (unsigned slot = 0; window && slot < slots; ++slot) {
        if (entry(slot)) continue;
        auto frame = pool.take();
        if (!frame) return 0;
        entry(slot) = pool.physical(frame) | present | writable | no_execute;
        const auto base = window + slot * stride + page;
        flush(base);
        return base;
    }
    return 0;
}

bool mapped(uintptr_t address) {
    const auto offset = address - window;
    return window && offset < slots * stride && offset / page % 2 && entry(offset / stride);
}

bool release(PagePool& pool, uintptr_t base) {
    InterruptGuard guard;
    if (base % page || !mapped(base)) return false;
    auto& mapping = entry((base - window) / stride);
    const auto frame = pool.direct(mapping & 0x000ffffffffff000);
    mapping = 0;
    flush(base);
    return pool.release(frame);
}

int guard(uintptr_t address) {
    const auto offset = address - window;
    if (!window || offset >= slots * stride || offset / page % 2) return -1;
    return int(offset / stride);
}
}
