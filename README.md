# GlassOS

*English | [Italiano](README.it.md)*

A "glass box" toy operating system for demonstrating the concepts of
[OSTEP](https://pages.cs.wisc.edu/~remzi/OSTEP/) live. It runs on 64-bit
RISC-V inside QEMU, is written in C, and every important event is printed on
the serial console as a trace line. A Python script turns the trace into a
Gantt chart and the book's metrics, and prints the OSTEP simulator command
that models the same experiment.

- [The blocks](#the-blocks)
- [Requirements](#requirements)
- [Quick start](#quick-start)
- [OSTEP chapters and blocks](#ostep-chapters-and-blocks)
- [Labs](#labs)

## The blocks

The course is split into five blocks. Each block is a **separate folder** with
its own kernel, programs, demos and documentation: it contains everything of
the previous block plus the new parts. A finished block does not change any
more, so its handout, its addresses and its numbers stay valid.

| Block | Lectures | OSTEP | Topic | Folder | Status |
|---|---|---|---|---|---|
| 1 | 1-3 | ch. 4-9 | processes, limited direct execution, scheduling | [`block1/`](block1/README.md) | complete |
| 2 | 4-9 | ch. 13-23 | memory: address spaces, paging, TLB, swapping | [`block2/`](block2/README.md) | complete |
| 3 | 10-15 | ch. 10, 26-32 | concurrency: more CPUs, locks, condition variables, semaphores | | planned |
| 4 | 16-18 | ch. 36-38 | devices, disks, RAID | | planned |
| 5 | 19-22 | ch. 39-42 | file systems | | planned |

## Requirements

Ubuntu/Debian, or Windows with WSL Ubuntu:

```bash
sudo apt install gcc-riscv64-unknown-elf qemu-system-misc python3 make
```

macOS (Homebrew): the compiler is called `riscv64-elf-gcc`. The Makefile
detects which name is installed, so the same commands work on Linux and macOS
(to force a prefix, use for example `make TOOLPREFIX=riscv64-elf- qemu`).

```bash
brew install riscv64-elf-gcc qemu
```

If Homebrew stops with *"Your Command Line Tools (CLT) does not support macOS"*,
update Apple's developer tools (System Settings → General → Software Update,
or `sudo xcode-select --install`) and run `brew install` again.

## Quick start

```bash
cd block1          # or block2
make qemu          # start the shell; exit with "halt" or Ctrl-A x
make demo D=demos/fifo-sjf.txt
```

Each block's README lists its commands, programs and demos.

## OSTEP chapters and blocks

The chapters of block 1, with the files that implement them, are in the
[block 1 README](block1/README.md#ostep-chapters-and-glassos-components).
The other chapters:

| Ch. | Topic | Block | Component | Status | OSTEP homework |
|---|---|---|---|---|---|
| 13 | Address spaces | 2 | regions (code, rodata, data, heap, guard, stack), `vmmap` | done | |
| 14 | Memory API | 2 | `sbrk`, user `malloc`, invalid accesses explained by the kernel | done | `null.c` |
| 15 | Address translation | 2 | base & bounds mode, `xlate` | done | `relocation.py` |
| 16 | Segmentation | 2 | segmentation mode (code, heap, stack), external fragmentation, compaction | done | `segmentation.py` |
| 17 | Free-space management | 2 | `falloc`: a free list in a real heap, best / worst / first fit, list orders, coalescing; `vm fit=` for the segment memory | done | `malloc.py` |
| 18 | Paging | 2 | `vtop`: translation level by level | done | `paging-linear-translate.py` |
| 19 | TLB | 2 | a TLB model with hit and miss counters: size, LRU / FIFO / random, flush or ASIDs | done | `tlb.c` |
| 20 | Smaller tables | 2 | page table size in `vmmap`: multi-level vs linear | done | `paging-multilevel-translate.py` |
| 21-22 | Swapping | 2 | lazy allocation, demand paging, swap, FIFO / LRU / OPT / clock / random, thrashing | done | `mem.c`, `paging-policy.py` |
| 10 | Multiprocessor scheduling | 3 | more CPUs, per-CPU queues | planned | `multi.py` |
| 26-27 | Threads | 3 | `clone`, user threads, a shared counter without locks | planned | `x86.py`, `threads-api` |
| 28 | Locks | 3 | test-and-set, ticket, yield and sleeping locks | planned | `x86.py` |
| 29 | Lock-based data structures | 3 | exact and approximate counters, list, hash table | planned | |
| 30 | Condition variables | 3 | `cv_wait` / `cv_signal`, producer/consumer | planned | `threads-cv` |
| 31 | Semaphores | 3 | semaphores built on locks and CVs | planned | `threads-sema` |
| 32 | Concurrency bugs | 3 | deadlock detector on the lock-order graph | planned | `threads-bugs` |
| 36 | I/O devices | 4 | UART with interrupts, virtio-blk with DMA | planned | |
| 37 | Hard disk drives | 4 | seek and rotation model, FIFO / SSTF / SCAN | planned | `disk.py` |
| 38 | RAID | 4 | RAID 0 / 1 / 4 / 5, simulated disk failure | planned | `raid.py` |
| 39 | Files and directories | 5 | `open`, `read`, `write`, `link`, `unlink`, file descriptors | planned | |
| 40 | File system implementation | 5 | vsfs: superblock, bitmaps, inodes, `fsdump` | planned | `vsfs.py` |
| 41 | FFS | 5 | cylinder-group allocation | planned | `ffs.py` |
| 42 | Crash consistency | 5 | journaling, simulated crash, `fsck` | planned | `fsck.py` |

## Labs

| Lab | Block | OSTEP |
|---|---|---|
| [A new system call](block1/docs/lab-syscall.md): `getppid`, `getprocinfo`, the cost of a system call | 1 | ch. 6 |
| [A buddy allocator](block2/docs/lab-buddy.md): splitting and joining blocks of 2^k bytes, internal and external fragmentation | 2 | ch. 17 |
| [Two replacement policies](block2/docs/lab-replace.md): MRU and UNOPT as plugins, compared with `paging-policy.py` | 2 | ch. 22 |
| [Copy-on-write `fork`](block2/docs/lab-cow.md): reference counts, shared pages, the copy-on-write fault | 2 | ch. 23 |

The solutions are kept in a separate private repository, for instructors.
