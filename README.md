# RunQueue64

RunQueue64 is a single-core x86-64 kernel for studying CPU scheduling. Boot
the ISO to see which worker ran on each timer tick, step through the decisions,
then compare policies on the same input sequence. The kernel, shell and
framebuffer renderer use freestanding C++20 and x86-64 assembly.

![RunQueue64 framebuffer showing the adaptive scheduler at tick 5](docs/timeline.png)

## Boot in QEMU

From the repository root on x86-64 Ubuntu or WSL2 with GUI support, run

```sh
sudo apt install g++ make binutils curl ca-certificates xorriso python3 qemu-system-x86 qemu-system-gui ovmf
make -j4
make gui
```

Use `make run` for the serial console without a window. Type `halt` to quit.
The first build downloads a pinned [Limine](https://github.com/limine-bootloader/limine)
archive and verifies its SHA-256 digest. The BIOS and UEFI image is
`build/runqueue64.iso` and includes Limine's redistribution notice.

| Control | Action |
| --- | --- |
| F1 or `home` | Inspect the adaptive schedule |
| Left / right | Move the selected tick across a 60-tick capture |
| F2 or `compare` | Align the round-robin and adaptive timelines |
| F3 or `console` | Read command output |
| F4 | Run both experiments again and redraw |
| `help` | List the shell commands |

Follow the [two-minute demo](docs/demo.md) for a guided tour.

## What does a faster wake-up cost?

Two compute workers are always ready. A third worker models one tick of
input processing every four ticks, starting at tick 1. All three run tight
loops. A 100 Hz timer interrupts them. The kernel records decisions in
memory and draws only after the run so rendering stays off the interrupt path.

![QEMU capture of both policies aligned by timer tick](docs/compare.png)

| Policy | Total input wait, 15 arrivals | Worker A / B turns | Worst worker wait |
| --- | ---: | ---: | ---: |
| Round robin | 8 ticks | 23 / 22 | 2 ticks |
| Fixed priority | 0 ticks | 30 / 15 | 3 ticks |
| Multilevel feedback | 4 ticks | 26 / 19 | 3 ticks |
| Adaptive | 0 ticks | 23 / 22 | 2 ticks |

Fixed priority and adaptive scheduling both dispatch each input on arrival.
Fixed priority gives the first compute worker twice as many turns as the
second. The adaptive policy preserves the order of waiting workers across
wake-ups. [Reproduce the comparison and examine the limits](docs/benchmarks.md).

## Other experiments

| Command | What it exercises |
| --- | --- |
| `bench`, `trace` | Timer-driven round robin and adaptive dispatch, including a 12-decision trace |
| `priority`, `mlfq` | Fixed priorities and three feedback levels |
| `latency` | P50, P95, P99 and maximum delay for a deterministic replay |
| `mem`, `pages`, `heap` | Frame counts, aligned allocation, zeroing, invalid frees and heap capacity |
| `jobs 8` | Create one to eight jobs, block on timers, exit and reclaim memory |
| `sync` | FIFO mutex handoff and two producers feeding two consumers |
| `isolate` | Exchange messages between two ring 3 programs and contain a page fault |
| `log`, `stack`, `break` | Kernel events, a symbolized call chain and a recoverable breakpoint |

![The client faults after a successful IPC exchange and the server exits normally](docs/console.png)

The fault in `isolate` is intentional. The client sends 41 from the last
eight bytes of its data page, receives 42 and tries to read a page mapped
only by the server. The kernel stops the client, resumes the server and
reclaims both address spaces. This exercise requires CPU support for NX.

## Verification

Run `make package` to create `build/release/runqueue64-0.1.0.tar.gz` with
the bootable ISO, matching debug ELF, checksums and [run instructions](docs/release.md).

```sh
make test                # Host checks and BIOS console session
make test-uefi           # Same console checks with OVMF
make test-display        # QEMU keyboard events and framebuffer captures
make test-fault          # Separate diagnostic ISO with a deliberate invalid opcode
make test-modules        # ISO contents, invalid modules and guest fault recovery
make sanitize            # Host allocator and policy tests with ASan and UBSan
make stress              # Four firmware and memory configurations
```

The dashboard expects a 32-bit RGB framebuffer of at least 1024 × 768.
Other display configurations fall back to serial. The user programs are
separately built boot modules with fixed mappings and a one-word mailbox per process.
There is no disk filesystem, external program loader or multicore support.

[Kernel architecture](docs/architecture.md) · [Experiments](docs/benchmarks.md) · [Development and debugging](CONTRIBUTING.md)
