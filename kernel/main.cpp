#include "kernel.hpp"
__attribute__((used, section(".requests"))) static volatile limine_hhdm_request hhdm{
    LIMINE_HHDM_REQUEST, 0, nullptr};

__attribute__((used, section(".begin"))) static volatile LIMINE_REQUESTS_START_MARKER
__attribute__((used, section(".requests"))) static volatile LIMINE_BASE_REVISION(3)
__attribute__((used, section(".requests"))) static volatile limine_memmap_request memory{
    LIMINE_MEMMAP_REQUEST, 0, nullptr};
__attribute__((used, section(".end"))) static volatile LIMINE_REQUESTS_END_MARKER


__attribute__((used, section(".requests"))) static volatile limine_framebuffer_request display{
    LIMINE_FRAMEBUFFER_REQUEST, 0, nullptr};
__attribute__((used, section(".requests"))) static volatile limine_kernel_file_request image{
    LIMINE_KERNEL_FILE_REQUEST, 0, nullptr};
extern bool equal(const char*, const char*);
[[gnu::noinline]] static void diagnostic_probe() {
    asm volatile("ud2");
}

[[gnu::noinline]] static unsigned overflow_probe(unsigned depth) {
    volatile unsigned char local[128];
    local[0] = depth;
    return depth == ~0u ? 0 : overflow_probe(depth + 1) + local[0];
}

constexpr unsigned port = 0x3f8;
constinit PagePool pages{};
constinit Heap heap{};
constinit Jobs jobs{};
extern "C" [[noreturn]] void start() {
    asm volatile("cli");
    out(port + 1, 0);
    out(port + 3, 0x80); // Access the divisor for 115200 baud.
    out(port, 1);
    out(port + 1, 0);
    out(port + 3, 3);
    out(port + 2, 7);
    if (!LIMINE_BASE_REVISION_SUPPORTED) {
        print("Unsupported boot protocol\n");
        for (;;) asm volatile("hlt");
    }
    x86::init();
    event("GDT, TSS and interrupt gates installed");
    if (!memory.response || !hhdm.response || !pages.init(*memory.response, hhdm.response->offset)) {
        print("Cannot initialize physical memory\n");
        for (;;) asm volatile("hlt");
    }
    if (!stacks::init(hhdm.response->offset)) {
        print("Cannot map kernel stacks\n");
        for (;;) asm volatile("hlt");
    }
    print("\033[96mRunQueue64\033[0m  /  x86_64  /  preemptive lab\nType help for commands.\n");

    event("Physical memory regions indexed");
    screen::init(display.response && display.response->framebuffer_count ?
                 display.response->framebuffers[0] : nullptr);
    if (image.response && image.response->kernel_file->cmdline) {
        const char* probe = image.response->kernel_file->cmdline;
        if (equal(probe, "fault-test")) diagnostic_probe();
        if (equal(probe, "stack-test") &&
            jobs.spawn(heap, pages, [](unsigned id) { overflow_probe(id); })) jobs.run();
    }
    experiment(false, false, true);
    experiment(true, false, true);
    event("Timer capture complete");
    screen::view(0);
    shell_loop();
}
