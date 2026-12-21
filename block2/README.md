# GlassOS, block 2: memory

*English | [Italiano](README.it.md)*

Block 2 of [GlassOS](../README.md) (lectures 4-9, OSTEP chapters 13-23):
memory virtualization. It contains all of [block 1](../block1/README.md)
(processes, traps, the five scheduling policies, the demos) plus the new parts.

This folder is self-contained: run every command from here (`cd block2`).
Installation is described in the [main README](../README.md#requirements).

**Status:**

| Lecture | Topic | OSTEP | Status |
|---|---|---|---|
| 4 | Address spaces, memory API | ch. 13-14 | done |
| 5 | Base & bounds, segmentation | ch. 15-16 | done |
| 6 | Free-space management | ch. 17 | done |
| 7 | Paging, multi-level tables | ch. 18, 20 | done |
| 8 | TLB | ch. 19 | done |
| 9 | Swapping: mechanisms and policies | ch. 21-22 | done |

- [Usage](#usage)
- [What is new](#what-is-new)
- [Internals handout](docs/internals-block2.md): regions, `sbrk` and `malloc`, page faults, `vtop` and page table sizes, the TLB, swap and replacement policies, base and bounds and segmentation, free-space management; with review questions and answers
- Labs: [a buddy allocator](docs/lab-buddy.md) (ch. 17), [two replacement policies](docs/lab-replace.md) (ch. 22), [copy-on-write `fork`](docs/lab-cow.md) (ch. 23)

## Usage

```bash
make qemu
make demo D=demos/address-space.txt
```

### Demos

| Demo | Lecture | What it shows |
|---|---|---|
| `address-space.txt` | 4 | the regions of a process, `mem & mem` (same address, different integers), invalid accesses explained, stack overflow, eager and lazy heap |
| `segmentation.txt` | 5 | base and bounds (no protection inside the block, wasted free space), segments with their table and permissions, external fragmentation and compaction |
| `freespace.txt` | 6 | `falloc` with best, worst and first fit on the same operations, coalescing, 1000 random operations; `vm fit=` on the segment memory, where only best fit keeps a hole big enough |
| `paging.txt` | 7 | `vtop` on code, stack, an unmapped address and the kernel; page table size as the heap grows, compared with a linear table |
| `tlb.txt` | 8 | the array of §19.2 (70% hits), the TLB size found as in the ch. 19 homework, context switches with flush or ASIDs |
| `swap.txt` | 9 | FIFO, LRU, OPT, clock and random on the example of ch. 22 and on a loop, with the output of `paging-policy.py` rebuilt by `tools/paging.py` |
| `lab-buddy.txt`, `lab-replace.txt`, `lab-cow.txt` | labs | run `buddytest`, `repltest` and `cowtest`, the checkers of the three labs |
| `thrashing.txt` | 9 | two jobs whose working sets fit in 6 frames and not in 4: 90% against 0% hits, the time almost triples |

All the [block 1 demos](../block1/README.md#demos) work here too, with the same results.

### New shell commands

| Command | Effect |
|---|---|
| `vm` | show the memory settings |
| `vm lazy=0\|1` | heap pages allocated by `sbrk` (0, default) or at the first access (1) |
| `vmmap [PID]` | regions, present pages and page table size of a process (default: the shell) |
| `vtop PID ADDR` | translate a virtual address level by level (`ADDR` in hex, `0x...`) |
| `vm frames=N` | give the heap pages N physical frames, the rest goes to swap (0 = swap off, default) |
| `vm replace=fifo\|lru\|opt\|clock\|random` | replacement policy |
| `vm disk=T` | each page-in or page-out costs T ticks; `vm seed=N` seeds `random` |
| `vm tlb=N` | turn on a model of a TLB with N entries for the heap pages (0 = off, default) |
| `vm tlbreplace=lru\|fifo\|random asid=0\|1` | TLB replacement; ASIDs (1) or a flush at every context switch (0) |
| `vm seg=off\|bb\|on [asize=KB]` | how the next programs are placed: paging (default), base and bounds (address space of asize KB), segments |
| `segs [PID]` | segment table of a process; without PID, the map of the segment memory |
| `xlate PID ADDR` | translate an address with base and bounds or the segment table |
| `compact` | move the segments together (compaction) |
| `vm fit=first\|best\|worst\|next` | placement policy of the segment memory (default first) |
| `vmstat [PID]` | swap and TLB references, hits, misses and hit rate (all processes, or one) |

The [block 1 commands](../block1/README.md#shell-commands) (`sched`, `trace`, `ps`, ...) are unchanged.

### New programs

| Program | What it does |
|---|---|
| `mem [N]` | `mem.c` from chapters 2 and 13: an integer on the heap, its address, incremented N times |
| `heap KB [TOUCH]` | grows the heap by KB kilobytes, touches TOUCH of them, prints its map |
| `fault null\|code\|kernel\|heap` | an invalid access on purpose (`null.c` from chapter 14 and more) |
| `stack` | recursion until the stack runs into the guard page |
| `refs 0,1,2,...` / `refs loop N R` | touches heap pages in the given order (the `-a` of `paging-policy.py`) |
| `tlb N [R]` / `tlb sweep MAX [R]` / `tlb array N SIZE OFF` | TLB hit rate: N pages, a sweep over 1, 2, 4, ... pages, or the array of §19.2 |
| `seginfo` | its own base and bounds or segment table, and a few of its addresses translated |
| `hold KB T [W [compact\|show]]` | waits W ticks, takes KB of heap, keeps it for T ticks: fills the segment memory; `show` prints its map |
| `falloc -p BEST\|WORST\|FIRST [-C] -A +10,-0,...` | a free list in real memory, with the options and the output of `malloc.py` (also `-S -b -H -a -l`, and random operations with `-n -r -P -s`) |
| `repltest`, `cowtest [bench]`, `buddytest [show\|frag]` | the checkers of the labs |
| `wset N R` | a job with a working set of N pages, R rounds, 1 tick of CPU per page |

## What is new

- **Regions** (`kernel/vmspace.c`, `struct region` in `kernel/proc.h`): each
  process knows its code, rodata, data, heap, guard page and stack.
- **`sbrk`** and a user **`malloc`/`free`** (`user/umalloc.c`, K&R free list).
- **Page faults handled**: lazy allocation of the heap, and a clear message
  for segmentation faults, protection faults and stack overflows.
- **`vmmap`** and **`vtop`**: the address space and the page table, visible
  from the shell.
- **Swap** (`kernel/swap.c`, `kernel/replace.c`): a frame limit, a swap
  device, page-in and page-out, five replacement policies as plugins, a disk
  latency that blocks the process.
- **Base and bounds and segments** (`kernel/seg.c`): contiguous blocks from
  1 MB of segment memory, first, best, worst or next fit (`vm fit=`);
  segments that grow or move, compaction.
- **Free-space management**: `falloc` (`user/falloc.c`) keeps a free list
  inside a real heap and prints the same output as `malloc.py`, line by line.
- **TLB model** (`kernel/tlb.c`): N entries, LRU / FIFO / random, flush or
  ASIDs at a context switch, invalidation when swap sends a page out.
- **Trace events** `SBRK`, `FAULT`, `REF`, `EVICT`, `VMPOLICY`, `TLB`, `TLBFLUSH`, `SEGMOVE`, `SEGFAIL`, `COMPACT`;
  `tools/paging.py` turns `REF` into the output of `paging-policy.py`.

The full list of changed files is in the
[handout, appendix A](docs/internals-block2.md#appendix-a-new-and-changed-files).
The [system call lab](../block1/docs/lab-syscall.md) of block 1 works here too:
numbers 15-19 are left free for it. Block 2 already has 17 system calls, so
`SYS_COUNT` becomes 19 at the end, not 16.
