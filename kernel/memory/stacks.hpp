#pragma once
#include "pages.hpp"

// Kernel stacks live in their own virtual window. An unmapped page below
// each one turns an overflow into a fault instead of silent corruption.
namespace stacks {
constexpr unsigned slots = 8;
bool init(uintptr_t direct_map);
uintptr_t take(PagePool& pool);
bool release(PagePool& pool, uintptr_t base);
bool mapped(uintptr_t address);
// Slot whose guard page contains the address, or -1.
int guard(uintptr_t address);
}
