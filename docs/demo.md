# Three-minute demo

Build once with `make -j4`, then start the guest with `make gui`. Click the
QEMU window so it receives the keyboard. Press Ctrl+Alt+G to release the
mouse if QEMU captures it.

| Step | Do this | What to look for |
| --- | --- | --- |
| 1 | Wait for the F1 timeline | 60 timer ticks under the adaptive policy. Tick 5 is selected: `INPUT`, `WAKE-UP`, 0 ticks waited. |
| 2 | Press right twice, then left twice | The selected worker, reason and wait change with the tick. |
| 3 | Press F2 | The same arrivals under both policies. Total input wait is 8 ticks for round robin and 0 for adaptive. Worker turns are 23 / 22 in both. |
| 4 | Type `priority` and press Enter | Input wait is also 0, but the compute workers get 30 / 15 turns. |
| 5 | Type `mix 8` and wait about five seconds | Eight real kernel jobs under each policy. Total wake-up wait is 60 ticks for round robin and 0 for adaptive. Fixed priority also reaches 0, but one compute job waits 65 ticks. |
| 6 | Type `sync` | Mutex handoff is verified, then 1,000 items pass through buffers of capacity 1 and 8. |
| 7 | Type `isolate` | Two ring 3 programs exchange 41 and 42. The client then faults on a page mapped only by the server. |
| 8 | Type `pages` | `64 pages verified`. The shell still works after the client fault, and all frames were returned. |
| 9 | Type `halt` | QEMU exits. |

The commands also work over serial with `make run`. Steps 1 to 3 need the
window; use `bench` for the same totals in text.

## What the demo does not show

- The timeline shows three fixed synthetic workers. `mix` uses real kernel
  jobs, but their workload is synthetic too.
- `isolate` runs two built-in programs in a fixed order. There is no general
  process scheduler or program loader.
- Waits are counted in 10 ms timer ticks, not measured as wall-clock latency.

See [the experiments](benchmarks.md) for the workload and its limits, and
[the architecture](architecture.md) for how each step works.

## Recording it

Record only the QEMU window at its native 1024 × 768 size. For a short clip,
steps 1, 3, 5 and 7 are enough.
