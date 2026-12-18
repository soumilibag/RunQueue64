#pragma once

// On a single CPU a nested guard restores the interrupt state of its caller.
class InterruptGuard {
#if !__STDC_HOSTED__
    unsigned long flags;
#endif
public:
    InterruptGuard() {
#if !__STDC_HOSTED__
        asm volatile("pushfq; pop %0; cli" : "=r"(flags) :: "memory");
#endif
    }
    ~InterruptGuard() {
#if !__STDC_HOSTED__
        asm volatile("push %0; popfq" :: "r"(flags) : "memory", "cc");
#endif
    }
    InterruptGuard(const InterruptGuard&) = delete;
    InterruptGuard& operator=(const InterruptGuard&) = delete;
};
