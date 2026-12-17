#include "kernel.hpp"

namespace {
const char* entries[32];
Word sequence;
}

// Shell context only. Callers supply strings with static lifetime.
void event(const char* message) {
    entries[sequence++ % 32] = message;
}

void show_log() {
    for (Word i = sequence > 32 ? sequence - 32 : 0; i < sequence; ++i) {
        print("["); number(i); print("] "); print(entries[i%32]); print("\n");
    }
}
