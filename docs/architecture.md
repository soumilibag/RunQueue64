# Kernel architecture

## Boot and physical memory

[Startup](../kernel/main.cpp) receives a Limine memory map, higher-half
direct map and optional framebuffer. The [x86 setup](../kernel/arch/x86.hpp)
installs a GDT, TSS, IDT and legacy interrupt controller before enabling
timer-driven workloads. The shell polls COM1 and the PS/2 controller with
interrupts masked. Each worker starts with interrupts enabled.

The [frame allocator](../kernel/memory/pages.hpp) walks regions identified
as usable at boot. Each extent stores a descriptor and byte tags at its
front. The first page of an allocation has a distinct tag from its
continuations. This lets the allocator reject partial, joined and repeated
frees before it changes the map. Alignment uses physical frame numbers.
Allocation scans for the first suitable run and optionally clears it.

A separate [16 KiB heap](../kernel/memory/heap.hpp) stores small objects.
It tracks 16-byte units with external length metadata. The shell creates
and reaps jobs with interrupts masked. A job cannot reclaim its own stack
because the outgoing interrupt frame still lives on it.

## Control transfers

The [assembly entry code](../kernel/arch/switch.S) saves general registers
before calling the [dispatcher](../kernel/scheduler/experiment.cpp).
Returning a different saved frame changes the stack restored by `iretq`.
One virtual CPU runs one experiment at a time.

| Vector | Operation |
| --- | --- |
| 3 | Report a kernel breakpoint and resume |
| 32 | Acknowledge IRQ0 and advance a timer workload |
| 48 | Save the shell context and enter an experiment |
| 49, 50, 51 | Sleep, exit or park a kernel job |
| 52 | Enter the ring 3 message and control interface |

The scheduling benchmark has three fixed workers. The [job scheduler](../kernel/scheduler/jobs.hpp)
has a separate eight-job limit and an idle stack. Its [synchronization primitives](../kernel/ipc/sync.hpp)
mask interrupts while changing wait queues. Each waiter resumes with its
own interrupt state. This design assumes a single CPU.

## Process isolation

The [isolation harness](../kernel/user/process.cpp) allocates eight zeroed
frames per program, including four levels of address translation. Each
root shares supervisor-only upper-half mappings. The low half maps code
at `0x400000`, private writable data at `0x401000` and a stack at
`0x403000`. Only the server maps `0x406000`. The TSS supplies a separate
kernel stack for transitions from ring 3.

The [client and server programs](../apps) load as separate Limine modules and use interrupt 52.
Before allocating either address space, the kernel checks both format identifiers,
payload lengths and CRC-32 checksums. These checks detect accidental corruption.
RAX selects exit, send, receive or yield. Send and receive accept an aligned
eight-byte word wholly inside the data page at RDI. A full destination or
empty inbox returns an error. The kernel validates the address and copies
through its direct map.

The client tries an invalid buffer, sends 41 and yields. The server checks
its private page, adds one to the request and sends the result. The client
checks 42 and reads the server-only address. The harness expects a user
read fault at that exact address. It resumes the server, checks its exit
and restores the original page table before freeing either allocation.
These trusted fixtures exercise isolation without providing a general
sandbox for arbitrary executables.

## Diagnostics and display

The linker rejects runtime global constructors. A first link establishes
text addresses. [Symbol generation](../tools/symbols.py) converts the sorted
text symbols into a read-only index for the second link. The
[fault reporter](../kernel/diagnostics/fault.cpp) bounds frame walking to
eight links within a single page. A partial trace is possible at a page
boundary or when the frame chain is damaged.

The [dashboard](../kernel/graphics/dashboard.cpp) draws a custom 5 × 7
bitmap alphabet, two 60-event captures and a scrollback buffer. F4 records
new samples. Dashboard numbers remain a snapshot while the shell is idle.
