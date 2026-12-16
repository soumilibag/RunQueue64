# RunQueue64

An x86-64 scheduling experiment in freestanding C++20 and assembly. Can a
kernel give periodic input a faster response while sharing the remaining
CPU time fairly? Boot the ISO in QEMU and run `bench`, then `trace` to see
which task won each scheduling decision.

## Reproduce the experiment

From the repository root on Ubuntu or WSL2, install the tools once.

```sh
sudo apt install g++ make curl ca-certificates xorriso qemu-system-x86 python3 ovmf
make test
make test-uefi
make run
```

The first build verifies a pinned [Limine](https://github.com/limine-bootloader/limine)
archive against its SHA-256 digest. The bootloader license is included in
`build/runqueue64.iso`. The UEFI test uses OVMF's 4M firmware files.
The interactive session uses BIOS and the terminal as a serial console.

| Command | What to look for |
| --- | --- |
| `bench` | Compare two policies with exactly 15 input arrivals each |
| `trace` | Inspect the first 12 adaptive decisions and the totals for all 60 ticks |
| `mem` | Usable RAM reported by Limine at boot |
| `pages` | Exercise pool exhaustion, page writes, reuse and invalid frees |
| `help` | List shell commands |
| `halt` | Exit the supplied QEMU configuration |

## Results on one virtual CPU

Two compute workers are always ready. A third worker represents one tick
of input processing at ticks 1, 5, 9 and every fourth tick through 57.
All workers run tight loops without yielding. A 100 Hz programmable
interval timer interrupts them. The kernel records decisions in memory
and prints them after the run to keep slow serial writes off the timer path.

| Policy | Total input wait | Worst input wait | Worker turns A / B | Worst worker wait |
| --- | ---: | ---: | ---: | ---: |
| Round robin | 8 ticks | 1 tick | 23 / 22 | 2 ticks |
| Adaptive | 0 ticks | 0 ticks | 23 / 22 | 2 ticks |

Wait counts scheduling ticks from readiness to dispatch. Zero means the
task ran at its scheduled arrival tick. Real device latency, wall-clock
throughput and arbitrary workloads remain unmeasured. Iteration counts
vary by host and confirm that each worker executed.

### A fairness bug

An early version resumed round robin immediately after the input worker.
Because arrivals were periodic, the same neighbor kept winning. The CPU
workers received 30 and 15 turns. The revised policy serves a task waiting
at least three ticks first, then a waking task, then the longest waiting
worker. Rotation breaks ties. The [policy test](tests/policy.cpp) checks
77 combinations of arrival period and phase, each over 1,200 decisions.
The [boot test](tests/boot.py) checks the actual ISO and the balanced split.

## Kernel design

- [x86 setup](kernel/x86.hpp) installs descriptor tables and routes IRQ0 to vector 32.
- [Interrupt stubs](kernel/switch.S) save general registers and restore the selected stack with `iretq`.
- [Page pool](kernel/pages.hpp) reserves 64 pages from a usable memory region. Each worker borrows a 4 KiB stack.
- [Dispatcher and shell](kernel/main.cpp) enter the experiment through interrupt 48 and resume the shell after 60 timer interrupts.
- [Scheduling policy](kernel/policy.hpp) chooses a runnable task and records the reason.

This milestone targets single-CPU QEMU. The shell polls COM1 with interrupts
masked between experiments. All tasks share kernel privilege and memory.
There is no general heap, user mode, filesystem or graphical display yet.

## First release checklist

- [x] Boot an x86-64 ISO under BIOS and UEFI in QEMU
- [x] Provide a serial console with memory and diagnostic commands
- [x] Allocate, validate and reclaim physical pages for kernel stacks
- [x] Preempt independent kernel workers using hardware timer interrupts
- [x] Compare two policies with decision traces and automated tests
- [ ] Add a heap and reusable task creation, blocking and exit
- [ ] Add priority and multilevel feedback scheduling
- [ ] Compare several workloads with latency distributions and event history
- [ ] Build the framebuffer dashboard and keyboard controls
- [ ] Automate release builds and publish a reproducible demo with results
