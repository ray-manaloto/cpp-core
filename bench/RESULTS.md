# Asio or the native loop: results

Measured on 31 December 2026 (UTC) at commit `ae9c401a`, ten rounds for each of the four builds on
each machine. [README.md](README.md) explains the cases and the program.

Since then the program checks more strictly on Linux that the owner was asleep. With that check, and at
a load of 30 to 35, at least 96% of the wakes in every run still found a sleeping owner. The numbers
below come from runs with less load, so they were not measured again.

| | Linux | macOS |
|---|---|---|
| Machine | AMD Ryzen 9 5900X, limited to 1.5 GHz | Apple M2 Max, macOS 27.3.1, mains power |
| Load during the run | 5 to 12, 24 hardware threads | 6 to 17, 12 processors |
| Compilers | GCC 16.2, clang-p2996 | GCC 16.2, clang-p2996 |

All times below belong to these conditions. The clock limit makes Linux times longer than usual, so
compare the engines with each other and not Linux with macOS.

## Recommendation

**Keep Asio as the default for now. Repair two places in the native loop, measure again with this
program, and then make the native loop the default on both systems.**

| | Linux | macOS |
|---|---|---|
| For native | Timers and reads that are already possible take 29 to 79% less time, and the gain is clear in every run. Some wakes took 7 to 18% less in the quietest run, but not in every run. | A stop from another thread wakes the owner in 3.8 µs instead of 16.6 µs. A cancelled timer takes half the time. |
| Against native | `poll()` over 64 quiet reads takes 36% (GCC) and 92% (clang-p2996) longer. In the quietest run, but not in every run, three smaller cases were slower with one compiler: a stop while the owner polls (+10%, GCC), a later read with 64 sockets (+10%, clang-p2996) and `poll()` over one quiet read (+7%, clang-p2996). | A timer that is due takes 12.0 µs instead of 0.9 µs. With 64 reads that are already possible, each takes 13.3 µs instead of 1.6 µs. |
| Default today | native would be the better one | Asio is the safer one |

(macOS times in this table are from clang-p2996.) Neither engine requests heap memory in any case. The
native loop also needs no Boost.Asio.

**The strongest argument against this recommendation:** on Linux the native loop is already ahead in
most cases, and waiting for a repair on macOS gives that away. The default could differ, native on
Linux and Asio on macOS. The price is that the same program then runs on two different engines, and a
fault seen on one system may not show on the other. A program that wants the speed on Linux now can
set `CPP_CORE_EXEC_NATIVE=ON`.

## Why the native loop is slow in two places

**On macOS, a question to the kernel can put the thread to sleep.** If nothing is ready, `kevent` with a
time limit of zero does not return at once. The kernel lets the thread wait for a deadline that has
already passed, which takes about 12 µs and few cycles
([`kqueue_scan`](https://github.com/apple-oss-distributions/xnu/blob/main/bsd/kern/kern_event.c)). The
native loop asks the kernel once between two events that it already has at hand, so that neither side
starves (`impl::run()`, `prefer_kernel` in `modules/exec/detail/native.hpp`). Asio asks once for a whole
batch. The table shows it: every slow case has one thread switch per operation, the fast ones have none.
The flag `KEVENT_FLAG_IMMEDIATE` of `kevent64` should avoid the sleep. That is read in the source and
not yet measured.

**On both systems, the native loop looks at every slot in each pass** (`impl::sweep()` in the same
file), even if nothing happened. Each look costs about 31 user instructions (Linux, GCC). A
socket has two slots and `poll()` makes two passes, so that is about 126 for each quiet socket. It
shows with 64 quiet reads. A mark for slots that need a visit would avoid it. The change is probably
small, 10 to 20 lines, but nothing is built or tested. A mark that is forgotten somewhere would lose a
wake, so it needs tests of its own.

A smaller point: a read that arrives later needs 6 system calls instead of 5, because the native loop
removes its interest before each delivery and adds it again. The time stays within the spread, except
with 64 sockets and clang-p2996 on Linux (+10%).

**Not a difference between the engines:** both check a file with `poll()` and a limit of zero before they
start a wait. On macOS that takes the same path in the kernel. `read/later` shows two thread switches
with both engines, one of them before the measured time begins.

## Median time, Asio → native, in microseconds

"≈" means that the middle halves of the ten rounds overlap, so the difference is smaller than the spread.

| Case | Linux, GCC | Linux, clang-p2996 | macOS, GCC | macOS, clang-p2996 |
|---|---:|---:|---:|---:|
| A timer that is due | 6.3 → 1.3 (-79%) | 6.4 → 1.3 (-79%) | 1.0 → 12.0 (+1100%) | 0.9 → 12.0 (+1235%) |
| A cancelled timer | 12.9 → 7.9 (-39%) | 12.8 → 7.9 (-39%) | 2.0 → 1.0 (-50%) | 1.8 → 0.8 (-52%) |
| A read that is already possible, 1 socket | 6.2 → 4.0 (-36%) | 6.3 → 4.0 (-36%) | 13.0 → 13.0 (same) | 13.2 → 13.3 (≈) |
| The same, 64 sockets | 5.4 → 3.9 (-29%) | 5.5 → 3.9 (-29%) | 1.6 → 13.3 (+748%) | 1.6 → 13.3 (+746%) |
| A read that arrives later, 1 socket | 14.8 → 15.7 (≈) | 14.4 → 16.6 (≈) | 5.0 → 5.0 (same) | 4.8 → 5.0 (≈) |
| The same, 64 sockets | 15.1 → 15.8 (≈) | 14.0 → 15.4 (+10%) | 5.0 → 5.0 (same) | 4.6 → 5.0 (≈) |
| A stop from another thread wakes the sleeping owner | 19.5 → 18.1 (-7%) | 19.9 → 17.1 (-14%) | 16.0 → 4.0 (-75%) | 16.6 → 3.8 (-77%) |
| The same, the owner polls | 5.9 → 6.5 (+10%) | 5.8 → 6.1 (≈) | 15.0 → 15.0 (same) | 14.9 → 14.9 (≈) |
| A bell from another process wakes the sleeping owner | 18.7 → 17.6 (≈) | 19.4 → 16.0 (-18%) | 6.0 → 5.0 (-17%) | 5.6 → 5.1 (-9%) |
| The same, 64 followers | 24.1 → 23.6 (≈) | 24.4 → 22.6 (≈) | 7.5 → 7.0 (≈) | 7.8 → 7.3 (≈) |
| A bell, the owner polls | 11.2 → 9.5 (-15%) | 11.0 → 9.2 (-16%) | 4.0 → 4.0 (same) | 4.3 → 3.9 (≈) |
| A job on the helper thread | 21.6 → 16.2 (-25%) | 21.6 → 21.0 (≈) | 4.0 → 4.0 (same) | 2.7 → 2.3 (-15%) |
| `poll()` over 1 quiet read | 1.2 → 1.1 (-6%) | 1.2 → 1.3 (+7%) | 12.0 → 12.0 (same) | 11.9 → 11.9 (≈) |
| `poll()` over 64 quiet reads | 2.0 → 2.7 (+36%) | 1.9 → 3.7 (+92%) | 12.0 → 13.0 (+8%) | 12.0 → 12.8 (+6%) |

Two earlier runs on Linux and one on macOS had more load. The large
differences for timers, for reads that are already possible and for a stop on macOS repeat in all of
them. On Linux, `poll()` over 64 quiet reads with GCC was within the spread in the first run. The
smaller differences on Linux, for wakes, for later reads and for `poll()` over one quiet read, were
within the spread in at least one of the earlier runs.
During the macOS run, other programs ran for a few seconds each. Small differences in time from that
single run mean little. The large ones also show in the thread switches and instructions.

### Accuracy with GCC on macOS

GCC 16.2 uses the wall clock there, in steps of 1 µs
([#125](https://github.com/ray-manaloto/cpp-core/issues/125)). Median and 99th percentile of single
operations are only that exact, and statements about single wakes on macOS rest on clang-p2996. A change
of the clock during the run would distort a sample. There is no sign of a large one. No mean is
negative, and a case took at most 101 ms longer in one round than usual, with clang-p2996 and its
monotonic clock 169 ms. The program does not save single samples, so a small step could go unnoticed.

## A shared address or a bell?

For one sleeping reader in another process, `address::wait` is quicker than a bell with either engine. It
needs one system call, a bell three (native) or four (Asio).

| | Linux, GCC | Linux, clang-p2996 | macOS, GCC | macOS, clang-p2996 |
|---|---:|---:|---:|---:|
| `address::wait` | 10.3 | 11.4 | 3.5 | 3.5 |
| Bell, native | 17.6 | 16.0 | 5.0 | 5.1 |
| Bell, Asio | 18.7 | 19.4 | 6.0 | 5.6 |

Median in microseconds. The value for the address comes from the Asio build. No loop takes part in it.

## All values

Each cell is Asio → native, the median over ten rounds, per operation. On Linux the counters cover the
owner's thread, on macOS its whole process. Both include the kernel.

### Linux, GCC 16.2 (1.5 GHz, load 5 to 12)

| Case | Instructions | Cycles | Median, ns | 99th percentile, ns | System calls | Thread switches | Heap requests |
|---|---:|---:|---:|---:|---:|---:|---:|
| `wake/thread/asleep` | 14,677 → 15,471 (+5%) | 35,894 → 33,013 (≈) | 19,515 → 18,134 (-7%) | 52,199 → 43,224 (-17%) | 6.00 → 5.00 (-17%) | 1.00 → 1.00 | 0.00 → 0.00 |
| `wake/thread/busy` | - | - | 5,890 → 6,460 (+10%) | 17,574 → 17,995 (≈) | - | - | - |
| `bell/process/asleep/1` | 12,117 → 10,498 (-13%) | 29,277 → 25,055 (≈) | 18,689 → 17,555 (≈) | 54,410 → 44,905 (≈) | 4.00 → 3.00 (-25%) | 1.00 → 1.00 | 0.00 → 0.00 |
| `bell/process/asleep/64` | 44,688 → 43,247 (-3%) | 45,800 → 41,719 (≈) | 24,050 → 23,560 (≈) | 53,540 → 57,869 (≈) | 4.00 → 3.00 (-25%) | 1.00 → 1.00 | 0.00 → 0.00 |
| `bell/process/busy/1` | - | - | 11,170 → 9,460 (-15%) | 26,375 → 23,015 (≈) | - | - | - |
| `address/process/asleep` | 7,299 → 7,348 (≈) | 16,060 → 15,095 (≈) | 10,290 → 9,925 (≈) | 27,600 → 23,980 (≈) | 1.00 → 1.00 | 1.00 → 1.00 | 0.00 → 0.00 |
| `read/later/1` | 12,622 → 15,578 (+23%) | 30,575 → 32,689 (≈) | 14,784 → 15,655 (≈) | 40,120 → 36,964 (≈) | 5.00 → 6.00 (+20%) | 1.00 → 1.00 | 0.00 → 0.00 |
| `read/later/64` | 15,172 → 22,766 (+50%) | 31,638 → 37,234 (≈) | 15,090 → 15,775 (≈) | 43,720 → 47,294 (≈) | 5.00 → 6.00 (+20%) | 1.00 → 1.00 | 0.00 → 0.00 |
| `read/ready/1` | 5,250 → 3,415 (-35%) | 9,660 → 6,130 (-37%) | 6,194 → 3,990 (-36%) | 9,850 → 5,880 (-40%) | 4.00 → 3.00 (-25%) | 0.00 → 0.00 | 0.00 → 0.00 |
| `read/ready/64` | 6,478 → 2,944 (-55%) | 8,319 → 5,952 (-28%) | 5,427 → 3,861 (-29%) | 7,282 → 5,338 (-27%) | 3.02 → 3.00 | 0.00 → 0.00 | 0.00 → 0.00 |
| `timer/due` | 6,048 → 1,711 (-72%) | 9,684 → 1,981 (-80%) | 6,275 → 1,300 (-79%) | 9,614 → 1,910 (-80%) | 3.00 → 1.00 (-67%) | 0.00 → 0.00 | 0.00 → 0.00 |
| `timer/cancel` | 10,435 → 6,423 (-38%) | 16,087 → 8,781 (-45%) | 12,910 → 7,935 (-39%) | 19,670 → 11,985 (-39%) | 4.00 → 2.00 (-50%) | 0.00 → 0.00 | 0.00 → 0.00 |
| `helper` | 11,819 → 10,928 (-8%) | 23,378 → 20,890 (-11%) | 21,630 → 16,195 (-25%) | 42,070 → 30,920 (≈) | 3.94 → 2.76 (-30%) | 1.00 → 1.00 | 0.00 → 0.00 |
| `poll/quiet/1` | 1,263 → 1,235 (-2%) | 1,772 → 1,671 (-6%) | 1,225 → 1,150 (-6%) | 1,925 → 1,570 (≈) | 1.00 → 1.00 | 0.00 → 0.00 | 0.00 → 0.00 |
| `poll/quiet/64` | 3,725 → 9,185 (+147%) | 2,959 → 4,123 (+39%) | 2,005 → 2,720 (+36%) | 3,000 → 3,750 (≈) | 1.00 → 1.00 | 0.00 → 0.00 | 0.00 → 0.00 |

### Linux, clang-p2996 (1.5 GHz, load 5 to 12)

| Case | Instructions | Cycles | Median, ns | 99th percentile, ns | System calls | Thread switches | Heap requests |
|---|---:|---:|---:|---:|---:|---:|---:|
| `wake/thread/asleep` | 14,533 → 15,526 (+7%) | 32,326 → 29,744 (≈) | 19,905 → 17,055 (-14%) | 51,299 → 39,460 (-23%) | 6.00 → 5.00 (-17%) | 1.00 → 1.00 | 0.00 → 0.00 |
| `wake/thread/busy` | - | - | 5,760 → 6,060 (≈) | 16,050 → 16,240 (≈) | - | - | - |
| `bell/process/asleep/1` | 11,359 → 10,335 (-9%) | 26,451 → 22,091 (-16%) | 19,395 → 15,994 (-18%) | 55,425 → 38,164 (-31%) | 4.00 → 3.00 (-25%) | 1.00 → 1.00 | 0.00 → 0.00 |
| `bell/process/asleep/64` | 43,702 → 42,728 (-2%) | 43,641 → 40,133 (≈) | 24,444 → 22,560 (≈) | 60,129 → 54,895 (≈) | 4.00 → 3.00 (-25%) | 1.00 → 1.00 | 0.00 → 0.00 |
| `bell/process/busy/1` | - | - | 11,024 → 9,240 (-16%) | 22,870 → 19,840 (-13%) | - | - | - |
| `address/process/asleep` | 7,213 → 7,193 (≈) | 16,530 → 15,309 (≈) | 11,385 → 9,900 (≈) | 30,185 → 24,430 (≈) | 1.00 → 1.00 | 1.00 → 1.00 | 0.00 → 0.00 |
| `read/later/1` | 12,589 → 15,724 (+25%) | 31,773 → 35,020 (≈) | 14,395 → 16,594 (≈) | 37,700 → 41,260 (≈) | 5.00 → 6.00 (+20%) | 1.00 → 1.00 | 0.00 → 0.00 |
| `read/later/64` | 14,918 → 23,012 (+54%) | 31,464 → 36,538 (+16%) | 14,020 → 15,360 (+10%) | 31,255 → 38,780 (≈) | 5.00 → 6.00 (+20%) | 1.00 → 1.00 | 0.00 → 0.00 |
| `read/ready/1` | 5,128 → 3,442 (-33%) | 9,687 → 6,134 (-37%) | 6,280 → 4,020 (-36%) | 9,270 → 5,675 (-39%) | 4.00 → 3.00 (-25%) | 0.00 → 0.00 | 0.00 → 0.00 |
| `read/ready/64` | 6,300 → 2,970 (-53%) | 8,449 → 6,010 (-29%) | 5,472 → 3,901 (-29%) | 7,492 → 5,393 (-28%) | 3.02 → 3.00 | 0.00 → 0.00 | 0.00 → 0.00 |
| `timer/due` | 5,886 → 1,682 (-71%) | 9,823 → 1,968 (-80%) | 6,420 → 1,335 (-79%) | 9,460 → 2,044 (-78%) | 3.00 → 1.00 (-67%) | 0.00 → 0.00 | 0.00 → 0.00 |
| `timer/cancel` | 10,268 → 6,606 (-36%) | 16,036 → 8,979 (-44%) | 12,824 → 7,855 (-39%) | 19,010 → 12,040 (-37%) | 4.00 → 2.00 (-50%) | 0.00 → 0.00 | 0.00 → 0.00 |
| `helper` | 11,733 → 11,157 (-5%) | 23,689 → 21,324 (-10%) | 21,630 → 20,975 (≈) | 41,680 → 40,814 (≈) | 4.00 → 3.00 (-25%) | 1.00 → 1.00 | 0.00 → 0.00 |
| `poll/quiet/1` | 1,129 → 1,649 (+46%) | 1,790 → 1,845 (+3%) | 1,180 → 1,260 (+7%) | 1,740 → 1,565 (≈) | 1.00 → 1.00 | 0.00 → 0.00 | 0.00 → 0.00 |
| `poll/quiet/64` | 3,404 → 14,395 (+323%) | 2,923 → 5,631 (+93%) | 1,920 → 3,690 (+92%) | 2,855 → 6,515 (+128%) | 1.00 → 1.00 | 0.00 → 0.00 | 0.00 → 0.00 |

### macOS, GCC 16.2 (load 6 to 17, times in steps of 1 µs)

| Case | Instructions | Cycles | Median, ns | 99th percentile, ns | System calls | Thread switches | Heap requests |
|---|---:|---:|---:|---:|---:|---:|---:|
| `wake/thread/asleep` | 65,129 → 52,950 (-19%) | 32,432 → 26,117 (-19%) | 16,000 → 4,000 (-75%) | 25,000 → 8,500 (-66%) | 8.00 → 7.00 (-12%) | 4.00 → 3.00 (-25%) | 0.00 → 0.00 |
| `wake/thread/busy` | - | - | 15,000 → 15,000 | 24,000 → 23,500 (≈) | - | - | - |
| `bell/process/asleep/1` | 22,533 → 19,595 (-13%) | 11,454 → 9,737 (-15%) | 6,000 → 5,000 (-17%) | 10,500 → 11,000 (≈) | 4.00 → 3.00 (-25%) | 1.00 → 1.00 | 0.00 → 0.00 |
| `bell/process/asleep/64` | 59,863 → 56,017 (-6%) | 20,090 → 18,337 (-9%) | 7,500 → 7,000 (≈) | 17,000 → 12,000 (≈) | 4.00 → 3.00 (-25%) | 1.00 → 1.00 | 0.00 → 0.00 |
| `bell/process/busy/1` | - | - | 4,000 → 4,000 | 10,500 → 9,500 (≈) | - | - | - |
| `address/process/asleep` | 14,928 → 14,958 (≈) | 7,568 → 7,768 (≈) | 3,500 → 3,500 | 7,000 → 10,000 (+43%) | 1.00 → 1.00 | 1.00 → 1.00 | 0.00 → 0.00 |
| `read/later/1` | 41,061 → 42,816 (+4%) | 19,353 → 17,964 (≈) | 5,000 → 5,000 | 10,000 → 10,500 (≈) | 5.00 → 6.00 (+20%) | 2.00 → 2.00 | 0.00 → 0.00 |
| `read/later/64` | 43,663 → 49,889 (+14%) | 20,878 → 20,842 (≈) | 5,000 → 5,000 | 12,500 → 9,500 (≈) | 5.00 → 6.00 (+20%) | 2.00 → 2.00 | 0.00 → 0.00 |
| `read/ready/1` | 25,725 → 24,824 (-4%) | 9,334 → 7,765 (-17%) | 13,000 → 13,000 | 20,000 → 19,500 (≈) | 3.00 → 3.00 | 1.00 → 1.00 | 0.00 → 0.00 |
| `read/ready/64` | 16,571 → 24,328 (+47%) | 4,549 → 7,687 (+69%) | 1,562 → 13,258 (+748%) | 2,000 → 16,539 (+727%) | 2.02 → 3.00 (+49%) | 0.02 → 1.00 (+0.98) | 0.00 → 0.00 |
| `timer/due` | 10,538 → 11,582 (+10%) | 3,159 → 4,149 (+31%) | 1,000 → 12,000 (+1100%) | 1,000 → 17,000 (+1600%) | 3.00 → 1.00 (-67%) | 0.00 → 1.00 (+1.00) | 0.00 → 0.00 |
| `timer/cancel` | 18,711 → 8,491 (-55%) | 5,339 → 2,160 (-60%) | 2,000 → 1,000 (-50%) | 2,000 → 1,000 (-50%) | 5.00 → 2.00 (-60%) | 0.00 → 0.00 | 0.00 → 0.00 |
| `helper` | 43,456 → 37,257 (-14%) | 18,202 → 15,206 (-16%) | 4,000 → 4,000 | 9,500 → 9,000 (≈) | 4.13 → 3.06 (-26%) | 1.58 → 1.82 (+15%) | 0.00 → 0.00 |
| `poll/quiet/1` | 11,494 → 11,339 (-1%) | 4,404 → 3,992 (-9%) | 12,000 → 12,000 | 16,500 → 16,500 | 1.00 → 1.00 | 1.00 → 1.00 | 0.00 → 0.00 |
| `poll/quiet/64` | 13,526 → 22,305 (+65%) | 5,152 → 7,089 (+38%) | 12,000 → 13,000 (+8%) | 18,000 → 18,000 | 1.00 → 1.00 | 1.00 → 1.00 | 0.00 → 0.00 |

### macOS, clang-p2996 (load 6 to 17)

| Case | Instructions | Cycles | Median, ns | 99th percentile, ns | System calls | Thread switches | Heap requests |
|---|---:|---:|---:|---:|---:|---:|---:|
| `wake/thread/asleep` | 64,662 → 53,111 (-18%) | 31,480 → 27,901 (≈) | 16,646 → 3,834 (-77%) | 39,438 → 10,250 (-74%) | 8.00 → 7.00 (-12%) | 4.00 → 3.00 (-25%) | 0.00 → 0.00 |
| `wake/thread/busy` | - | - | 14,875 → 14,916 (≈) | 23,084 → 27,146 (≈) | - | - | - |
| `bell/process/asleep/1` | 22,437 → 19,440 (-13%) | 11,171 → 9,982 (-11%) | 5,625 → 5,125 (-9%) | 10,771 → 11,396 (≈) | 4.00 → 3.00 (-25%) | 1.00 → 1.00 | 0.00 → 0.00 |
| `bell/process/asleep/64` | 55,138 → 52,106 (-5%) | 19,250 → 17,946 (-7%) | 7,792 → 7,292 (≈) | 14,500 → 15,000 (≈) | 4.00 → 3.00 (-25%) | 1.00 → 1.00 | 0.00 → 0.00 |
| `bell/process/busy/1` | - | - | 4,333 → 3,854 (≈) | 9,834 → 9,563 (≈) | - | - | - |
| `address/process/asleep` | 14,909 → 14,889 (≈) | 8,054 → 7,893 (≈) | 3,500 → 3,375 (≈) | 7,230 → 6,500 (≈) | 1.00 → 1.00 | 1.00 → 1.00 | 0.00 → 0.00 |
| `read/later/1` | 40,676 → 42,848 (+5%) | 18,027 → 18,724 (≈) | 4,750 → 5,042 (≈) | 11,229 → 9,812 (≈) | 5.00 → 6.00 (+20%) | 2.00 → 2.00 | 0.00 → 0.00 |
| `read/later/64` | 43,599 → 49,548 (+14%) | 19,297 → 21,141 (≈) | 4,583 → 4,979 (≈) | 10,562 → 11,125 (≈) | 5.00 → 6.00 (+20%) | 2.00 → 2.00 | 0.00 → 0.00 |
| `read/ready/1` | 25,324 → 24,627 (-3%) | 8,392 → 7,802 (≈) | 13,208 → 13,270 (≈) | 19,188 → 19,958 (≈) | 3.00 → 3.00 | 1.00 → 1.00 | 0.00 → 0.00 |
| `read/ready/64` | 16,546 → 24,329 (+47%) | 4,519 → 7,994 (+77%) | 1,571 → 13,293 (+746%) | 2,008 → 17,771 (+785%) | 2.02 → 3.00 (+49%) | 0.02 → 1.00 (+0.98) | 0.00 → 0.00 |
| `timer/due` | 10,251 → 11,599 (+13%) | 3,048 → 4,091 (+34%) | 896 → 11,958 (+1235%) | 1,250 → 16,480 (+1218%) | 3.00 → 1.00 (-67%) | 0.00 → 1.00 (+1.00) | 0.00 → 0.00 |
| `timer/cancel` | 18,437 → 8,414 (-54%) | 5,140 → 2,172 (-58%) | 1,750 → 833 (-52%) | 2,250 → 1,125 (-50%) | 5.00 → 2.00 (-60%) | 0.00 → 0.00 | 0.00 → 0.00 |
| `helper` | 45,923 → 37,432 (-18%) | 18,846 → 14,499 (-23%) | 2,730 → 2,333 (-15%) | 13,624 → 11,730 (≈) | 4.29 → 3.10 (-28%) | 1.14 → 1.04 (-9%) | 0.00 → 0.00 |
| `poll/quiet/1` | 11,189 → 11,437 (+2%) | 4,065 → 4,237 (≈) | 11,917 → 11,938 (≈) | 16,938 → 17,271 (≈) | 1.00 → 1.00 | 1.00 → 1.00 | 0.00 → 0.00 |
| `poll/quiet/64` | 13,217 → 22,523 (+70%) | 4,644 → 6,928 (+49%) | 12,000 → 12,750 (+6%) | 17,562 → 18,500 (≈) | 1.00 → 1.00 | 1.00 → 1.00 | 0.00 → 0.00 |

## What these numbers do not show

- Other processors, or Linux without the clock limit.
- The time from starting a thread to its first work.
- The time to start a wait. It is in the counters but not in the times of remote wakes.
