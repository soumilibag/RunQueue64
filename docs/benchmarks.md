# Scheduling and synchronization experiments

## Compare dispatch policies

Run `bench`, `priority` and `mlfq` in the same guest. Each run begins
with fresh stacks. Input arrives at ticks 1, 5, …, 57. A wait is the
difference between the tick when the task became ready and the tick when
it was selected. Zero means same-tick dispatch. These counts do not
measure wall-clock keyboard latency or application throughput.

| Policy | Choice among runnable workers |
| --- | --- |
| Round robin | Start scanning after the previous worker |
| Priority | Give input the highest rank and rotate equal ranks |
| MLFQ | Demote compute workers after one and two ticks of service. Reset levels every 16 ticks. Input returns at the highest level. |
| Adaptive | Give priority to a waking task, otherwise prefer the longest wait. Run the oldest worker early when two deadlines coincide. |

Fixed priority repeats the same neighbor after each input turn. This
explains the 30 / 15 split. A separate continuous-input test exposed
another corner case. When two workers become ready at tick 0, postponing
both until tick 3 forces one to wait until tick 4. The adaptive policy
now selects the oldest worker after three ticks or when two workers have
each waited two ticks. This is the three-task case of the rule below.

## Mixed kernel jobs

`mix N` starts N kernel jobs with their own stacks. One is interactive, or
two when N is at least six. Each compute job runs until the timer has charged
it 20 ticks. Each interactive job repeats a short burst and a four-tick sleep
15 times. The next sleep starts only after the previous burst was served, so
a slow policy also receives its requests later. Results for `mix 8`:

| Policy | Wake-up wait, 30 wakes | Longest compute wait | Compute jobs finish |
| --- | ---: | ---: | ---: |
| Round robin | 60 ticks | 5 ticks | tick 120 |
| Fixed priority | 0 ticks | 65 ticks | ticks 90 to 120 |
| Multilevel feedback | 40 ticks | 9 ticks | ticks 110 to 120 |
| Adaptive | 0 ticks | 5 ticks | tick 120 |

![Console output of mix 8 under all four policies](mix.png)

In the console, `input_max` also includes the first dispatch of each
interactive job, which is not a wake-up. `wake_wait` excludes it.

Under fixed priority, compute jobs share one rank and the scan restarts
after the last interactive job, so the first ones are favored. Under MLFQ,
the boost every 16 ticks returns compute jobs to the top level, where they
compete with wake-ups.

The adaptive policy dispatches a waking job first unless that could make a
runnable job wait more than N ticks. A job with k older ones ahead of it
needs k further ticks, so the policy falls back to oldest first as soon as
its wait plus k reaches N. The [host test](../tests/policy.cpp) checks the
bound for one to eight tasks with random blocking, sleeping and wake-ups.
Equal waits do not imply equal throughput: ticks are charged to whichever
job the timer interrupts, so short bursts are not charged.

## Latency replay

`latency` runs the policy selection code over 4,000 simulated ticks. The
[histogram](../kernel/scheduler/latency.hpp) uses nearest rank, counting only
ready time. It rejects delays above 63 ticks rather than clipping them.

| Input policy | Samples | P50 | P95 | P99 | Max |
| --- | ---: | ---: | ---: | ---: | ---: |
| Round robin | 1,000 | 0 | 1 | 1 | 1 |
| Adaptive | 1,000 | 0 | 0 | 0 | 0 |

The [host checks](../tests/policy.cpp) compare 50,000 percentile queries
against sorted samples and exercise a million decisions per policy for
round robin and adaptive scheduling under sustained and irregular input.

## Contention and memory recovery

Run `sync` twice, then `isolate`, `heap` and `pages`. The mutex test
records the order of three waiters and verifies ownership transfer.
The [queue workload](../kernel/ipc/pipeline.hpp) sends 1,000 distinct IDs
through buffers of capacity 1 and 8. Dequeue order and delivery are checked
under the lock. Producers and consumers acquire a permit before taking the
mutex so a worker waiting for space cannot prevent its peer from draining
the queue. Wait counts can vary with timer placement.

A successful run returns all borrowed frames and restores 16,384 free heap
bytes. The page check borrows a 64-page aligned run, writes every word,
rejects partial frees and verifies zeroing on reuse.
