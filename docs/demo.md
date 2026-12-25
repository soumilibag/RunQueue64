# Two-minute demo

Build once with `make -j4`, then start the guest with `make gui`. Click the
QEMU window so it receives the keyboard. Press Ctrl+Alt+G to release the
mouse if QEMU captures it.

| Step | Do this | What to look for |
| --- | --- | --- |
| 1 | Wait for the F1 timeline | 60 timer ticks under the adaptive policy. Tick 5 is selected: `INPUT`, `WAKE-UP`, 0 ticks waited. |
| 2 | Press right twice, then left twice | The selected worker, reason and wait change with the tick. |
| 3 | Press F2 | The same arrivals under both policies. Total input wait is 8 ticks for round robin and 0 for adaptive. Worker turns are 23 / 22 in both. |
| 4 | Type `priority` and press Enter | Input wait is also 0, but the compute workers get 30 / 15 turns. |
| 5 | Type `sync` | Mutex handoff is verified, then 1,000 items pass through buffers of capacity 1 and 8. |
| 6 | Type `isolate` | Two ring 3 programs exchange 41 and 42. The client then faults on a page mapped only by the server. |
| 7 | Type `pages` | `64 pages verified`. The shell still works after the client fault, and all frames were returned. |
| 8 | Type `halt` | QEMU exits. |

The commands also work over serial with `make run`. Steps 1 to 3 need the
window; use `bench` for the same totals in text.

## What the demo does not show

- The four policies schedule three fixed synthetic workers. The kernel jobs
  behind `jobs` and `sync` use a separate round-robin scheduler.
- `isolate` runs two built-in programs in a fixed order. There is no general
  process scheduler or program loader.
- Waits are counted in 10 ms timer ticks, not measured as wall-clock latency.

See [the experiments](benchmarks.md) for the workload and its limits, and
[the architecture](architecture.md) for how each step works.

## Recording it

Record only the QEMU window at its native 1024 × 768 size. For a short clip,
steps 1, 3 and 6 are enough.
