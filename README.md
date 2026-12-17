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

For a longer check, run `make sanitize` and `make stress`. The first runs
the host-side allocator and policy tests under AddressSanitizer and
UndefinedBehaviorSanitizer. The second boots QEMU with 64 and 256 MiB
under BIOS and 128 and 512 MiB under UEFI. Each boot runs 18 synchronization
checks with interleaved task creation, memory checks and scheduler replays.

| Command | What to look for |
| --- | --- |
| `bench` | Compare two policies with exactly 15 input arrivals each |
| `trace` | Inspect the first 12 adaptive decisions and the totals for all 60 ticks |
| `latency` | Replay 1,000 input arrivals per policy and print dispatch delay percentiles |
| `sync` | Test mutex ownership and run the bounded queue with capacities 1 and 8 |
| `mem` | Usable RAM reported by Limine at boot |
| `pages` | Exercise pool exhaustion, page writes, reuse and invalid frees |
| `jobs 8` | Launch 1–8 kernel jobs, wait for them to exit and reclaim their stacks |
| `heap` | Check how many bytes remain in the 16 KiB kernel heap |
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
workers received 30 and 15 turns. The revised policy normally gives
priority to a waking task, then selects the longest waiting worker.
Rotation breaks ties.

Continuous input exposed another case. If both workers first become ready
at tick 0, delaying both until tick 3 forces one to wait until tick 4.
The scheduler now runs the oldest task at three ticks of wait, or at two
when another task is also approaching the limit. The [policy test](tests/policy.cpp)
checks 77 combinations of arrival period and phase and a million decisions
per policy alternating between sustained and irregular input.
The [boot test](tests/boot.py) checks the actual ISO and the balanced split.

### Dispatch delay distribution

`latency` calls the same selection policy in a deterministic 4,000-tick
replay. It reports nearest-rank percentiles separately for the two CPU
workers combined and the periodic input task. Each worker's wait starts
when it becomes ready. The policy tests check both CPU workers on every
tick for waits exceeding three ticks across the 77 scenarios.

| Input dispatch delay (simulated ticks) | Samples | P50 | P95 | P99 | Max |
| --- | ---: | ---: | ---: | ---: | ---: |
| Round robin | 1,000 | 0 | 1 | 1 | 1 |
| Adaptive | 1,000 | 0 | 0 | 0 | 0 |

These results depend on the four-tick arrival period. Use `bench` for
the shorter experiment driven by hardware timer interrupts in QEMU.

## Synchronization

`sync` first checks recursive acquisition, non-owner unlock rejection and
FIFO handoff among three waiting jobs.
It then runs [two producers and two consumers](kernel/pipeline.hpp).
Each producer submits 500 distinct IDs. The consumer checks the enqueue
sequence and records each delivered ID while holding the queue mutex.
The test fails on missing, duplicate or out-of-order deliveries.

Two counting semaphores track free slots and available items. A worker
waits for a permit before acquiring the mutex so it cannot sleep holding
the lock needed by its peer. The [wait queues](kernel/sync.hpp) transfer
permits directly to the oldest waiter. Interrupt masking protects this
handoff only on a single CPU.

## Task lifecycle

Run `jobs 8` twice, then `heap` and `pages`. Each batch should report
eight exits and 24 sleeps. Afterward all 16,384 heap bytes and 64 pages
should be available. The [heap](kernel/heap.hpp) uses first fit with
16-byte alignment. Its [host tests](tests/heap.cpp) cover fragmentation,
exhaustion, interior pointers and double frees.

The [job scheduler](kernel/jobs.hpp) runs a separate round-robin workload
from the fixed benchmark. Each job sleeps three times for a duration
based on its ID. An idle stack takes over when every job is asleep.
The shell releases stacks only after the last job has switched out.
The heap is single-core and allocation happens with interrupts masked.

## Kernel design

- [x86 setup](kernel/x86.hpp) installs descriptor tables and routes IRQ0 to vector 32.
- [Interrupt stubs](kernel/switch.S) save general registers and restore the selected stack with `iretq`.
- [Page pool](kernel/pages.hpp) reserves 64 pages from a usable memory region. Each worker borrows a 4 KiB stack.
- [Dispatcher and shell](kernel/main.cpp) enter the experiment through interrupt 48 and resume the shell after 60 timer interrupts.
- [Scheduling policy](kernel/policy.hpp) chooses a runnable task and records the reason.

This milestone targets single-CPU QEMU. The shell polls COM1 with interrupts
masked between experiments. All tasks share kernel privilege and memory.
There is no user mode, filesystem or graphical display yet.
