# RunQueue64 0.2.0

A single-core x86-64 kernel for studying CPU scheduling.
It boots in QEMU under legacy BIOS or UEFI (OVMF).

## Included

- Timer-driven preemption at 100 Hz with four policies: round robin, fixed
  priority, multilevel feedback and adaptive.
- Kernel jobs that run under any of the four policies, and a `mix` command
  that compares them on two to eight compute and interactive jobs.
- Guard pages below job and worker stacks, with overflows reported from a
  separate double-fault stack.
- A framebuffer dashboard for stepping through 60 recorded ticks and
  comparing round robin with adaptive scheduling.
- A physical frame allocator with aligned runs, a 16 KiB kernel heap, and
  checks for invalid and repeated frees.
- Kernel jobs with timed sleep, FIFO mutexes and counting semaphores.
- Two ring 3 programs in separate address spaces, with one-word mailboxes,
  NX data and stack pages, and recovery from guest faults and timeouts.
- Symbolized fault reports and a serial shell.

## Results

`mix 8`, six compute and two interactive kernel jobs:

| Policy | Wake-up wait, 30 wakes | Longest compute wait | Compute jobs finish |
| --- | ---: | ---: | ---: |
| Round robin | 60 ticks | 5 ticks | tick 120 |
| Fixed priority | 0 ticks | 65 ticks | ticks 90 to 120 |
| Multilevel feedback | 40 ticks | 9 ticks | ticks 110 to 120 |
| Adaptive | 0 ticks | 5 ticks | tick 120 |

Timer experiment, three workers, 60 ticks, 15 input arrivals:

| Policy | Total input wait | Worker A / B turns |
| --- | ---: | ---: |
| Round robin | 8 ticks | 23 / 22 |
| Fixed priority | 0 ticks | 30 / 15 |
| Multilevel feedback | 4 ticks | 26 / 19 |
| Adaptive | 0 ticks | 23 / 22 |

These figures describe fixed synthetic workloads.

## Known limits

- One CPU, tested in QEMU only.
- At most eight kernel jobs. The policies do not schedule user programs.
- User programs are limited to the two bundled modules.
- The boot and trap stacks have no guard page.
- No disk filesystem. The dashboard needs a 32-bit RGB display of at least
  1024 × 768; otherwise output is serial only.

## Download and run

`runqueue64-0.2.0.tar.gz` contains the bootable ISO, matching debug ELF,
checksums, the Limine license and [run instructions](release.md).
