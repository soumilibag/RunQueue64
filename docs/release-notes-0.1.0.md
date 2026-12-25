# RunQueue64 0.1.0

First release of a single-core x86-64 kernel for studying CPU scheduling.
It boots in QEMU under legacy BIOS or UEFI (OVMF).

## Included

- Timer-driven preemption at 100 Hz with four policies: round robin, fixed
  priority, multilevel feedback and adaptive.
- A framebuffer dashboard for stepping through 60 recorded ticks and
  comparing round robin with adaptive scheduling.
- A physical frame allocator with aligned runs, a 16 KiB kernel heap, and
  checks for invalid and repeated frees.
- Kernel jobs with timed sleep, FIFO mutexes and counting semaphores.
- Two ring 3 programs in separate address spaces, with one-word mailboxes,
  NX data and stack pages, and recovery from guest faults and timeouts.
- Symbolized fault reports and a serial shell.

## Result

Three workers, 60 ticks, 15 input arrivals:

| Policy | Total input wait | Worker A / B turns |
| --- | ---: | ---: |
| Round robin | 8 ticks | 23 / 22 |
| Fixed priority | 0 ticks | 30 / 15 |
| Multilevel feedback | 4 ticks | 26 / 19 |
| Adaptive | 0 ticks | 23 / 22 |

These figures describe one fixed synthetic workload.

## Known limits

- One CPU, tested in QEMU only.
- The policies apply to the three benchmark workers. Kernel jobs use a
  separate round-robin scheduler.
- User programs are limited to the two bundled modules.
- Kernel stacks have no guard pages, and double faults have no dedicated stack.
- No disk filesystem. The dashboard needs a 32-bit RGB display of at least
  1024 × 768; otherwise output is serial only.

## Download and run

`runqueue64-0.1.0.tar.gz` contains the bootable ISO, matching debug ELF,
checksums, the Limine license and [run instructions](release.md).
