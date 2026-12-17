#include "kernel.hpp"

// QEMU's emulated PS/2 controller starts in translated scan set 1.
// Poll alongside COM1. Extended arrow keys use the same low byte.
int read_key() {
    if (in(0x3fd) & 1) {
        unsigned byte = in(0x3f8);
        // The shell accepts ASCII. Values above 127 are reserved internally
        // for keyboard navigation and must never originate on the UART.
        return byte <= 127 ? int(byte) : -1;
    }
    if (!(in(0x64) & 1)) return -1;
    auto code = in(0x60);
    if (code >= 0x3b && code <= 0x3e) return 128 + code - 0x3b;
    if (code == 0x4b || code == 0x4d) return code == 0x4b ? 132 : 133;
    static constexpr char keys[] = "  1234567890-=\b qwertyuiop[]\n asdfghjkl;'@ \\zxcvbnm,./   ";
    if (code == 57) return ' ';
    if (code >= sizeof(keys)-1 || keys[code]==' ') return -1;
    return keys[code];
}
