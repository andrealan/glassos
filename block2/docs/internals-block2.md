*English | [Italiano](internals-block2.it.md)*

# GlassOS, block 2: internals handout

> All commands are run from the `block2` folder of the repository.

Block 2 takes GlassOS from virtualizing the CPU to virtualizing **memory**
(OSTEP, chapters 13-23). Block 2 contains all of block 1: processes, traps,
the scheduler and the demos work as before, and the
[block 1 handout](../../block1/docs/internals-block1.md) remains the reference
for those parts. This handout describes only what is new.

**Status:** lectures 4 (address space and memory API), 5 (base and bounds,
segmentation), 7 (paging and multi-level tables), 8 (the TLB) and 9
(swapping and replacement policies) are ready, and with lecture 6
(free-space management) block 2 is complete. The sections follow the order in which the
mechanisms are built, not the order of the book: the TLB comes after swap
because its model uses a mechanism of swap (§5.3), and base and bounds and
segmentation come last because GlassOS builds them on paging (§7.1).

## Contents

0. [What changes from block 1](#0-what-changes-from-block-1)
1. [The address space: regions](#1-the-address-space-regions-ch-13) (ch. 13)
2. [The memory API: `sbrk` and `malloc`](#2-the-memory-api-sbrk-and-malloc-ch-14) (ch. 14)
3. [Page faults](#3-page-faults-ch-14-and-21) (ch. 14 and 21)
4. [Paging from the inside: `vtop`](#4-paging-from-the-inside-vtop-ch-18-and-20) (ch. 18 and 20)
5. [Swapping: mechanisms and policies](#5-swapping-mechanisms-and-policies-ch-21-and-22) (ch. 21 and 22)
6. [The TLB](#6-the-tlb-ch-19) (ch. 19)
7. [Base and bounds and segmentation](#7-base-and-bounds-and-segmentation-ch-15-and-16) (ch. 15 and 16)
8. [Free-space management](#8-free-space-management-ch-17) (ch. 17)
9. [Review questions](#9-review-questions)

Appendices: [A. New and changed files](#appendix-a-new-and-changed-files) ·
[B. New system calls, keys and events](#appendix-b-new-system-calls-keys-and-events)

## 0. What changes from block 1

In block 1 memory was only the infrastructure `fork` needs: each process had
its own page table, `exec` loaded the program and a 16 KB stack, and any bad
access killed the process with a generic message.

In block 2 the kernel **knows what is in the address space** of each
process, and shows it:

| Before (block 1) | Now (block 2) |
|---|---|
| a process's memory is what `exec` loaded, nothing more | the process can grow: `sbrk` moves the end of the heap, `malloc` uses it |
| the page table is the only description of memory | **regions** say what *may* be there, the page table what is there *now* |
| a page fault always kills the process | a page fault can be normal: the kernel allocates the page and the program goes on (**lazy allocation**) |
| "load page fault": no explanation | the kernel says why: no region, wrong permission, stack exhausted |
| the page table can only be seen with gdb | `vmmap` shows regions and pages, `vtop` shows the translation level by level |
| a process can use all the free memory | with `vm frames=N` the heap gets N frames: the other pages go to **swap**, and a replacement policy chooses which |
| the TLB is invisible | with `vm tlb=N` a **model of the TLB** counts hits and misses of the heap pages |
| only paging | with `vm seg=bb` or `seg=on` new programs use **base and bounds** or **segments**, built on contiguous memory |
| `malloc` is a black box | `falloc` shows the free list of a real heap, with the policies and the output of `malloc.py`; `vm fit=` chooses the policy of the segment memory |

Block 2's boot output has four more lines:

```
[boot] vm       ch. 13-16 regions: code rodata data heap guard stack; heap allocated by sbrk
[boot] swap     ch. 21-22 swap device: 1024 slots of 4 KB (4 MB) in RAM; policies: fifo lru opt clock random
[boot] tlb      ch. 19    software TLB model, off: up to 64 entries, lru fifo random, asid
[boot] seg      ch. 15-17 segment memory 0x87aff000-0x87bff000 (1024 KB) for base and bounds and segments
```

## 1. The address space: regions (ch. 13)

> **In short.** OSTEP ch. 13 (the address space) and 16 (the idea of a segment).
> Files: `kernel/proc.h` (`struct region`), `kernel/exec.c`, `kernel/vmspace.c`.
> Command: `vmmap [PID]`.

### 1.1 The idea

Chapter 13 describes the address space as a set of parts: the code, the heap
growing up, the stack growing down, and free space in between. GlassOS turns
this picture into a data structure: each process has six **regions**, each
with a start, an end and permissions.

```c
enum { RG_CODE, RG_RODATA, RG_DATA, RG_HEAP, RG_GUARD, RG_STACK, NREGION };
struct region {
  uint64 start, end;        // [start, end); empty if start == end
  int perm;                 // PTE_R, PTE_W, PTE_X
};
// in struct proc:
  struct region rg[NREGION];   // the heap ends at rg[RG_HEAP].end, the "break"
  int nfaults;                 // page faults resolved by allocating a page
```

Regions are the software version of chapter 16's **segments**: a base, a
limit and permissions. The difference is that here the hardware does not use
them to translate addresses (Sv39 paging always does that): the kernel uses
them to decide what to do when an access fails (§3).

### 1.2 What a process's address space looks like

```
 0x80000000 ┌─────────────────────┐ USER_TOP
            │ stack, 16 KB   rw-  │ 4 pages, allocated by exec
 0x7fffc000 ├─────────────────────┤
            │ guard, 4 KB    ---  │ never mapped: touching it means the stack ran out
 0x7fffb000 ├─────────────────────┤
            │                     │
            │   free space        │ the heap can grow up to here
            │                     │
            ├─────────────────────┤ ← the "break": end of the heap, moved by sbrk
            │ heap           rw-  │ starts empty, on the page after the program
            ├─────────────────────┤
            │ data and bss   rw-  │ ┐
            │ rodata         r--  │ ├ the PT_LOAD segments of the ELF file
            │ code           r-x  │ ┘
 0x40001000 ├─────────────────────┤
            │ (not mapped)        │
 0x40000000 └─────────────────────┘ USER_BASE
```

`kexec` builds the regions while loading the program: each ELF segment
becomes the `code` region (if executable), `data` (if writable) or `rodata`.
The heap starts empty on the page after the last segment; the stack and the
guard are fixed at the top. `kfork` copies the regions together with the memory.

### 1.3 How to see it: `vmmap`

```
glass$ vmmap
pid 2 (sh): page table 0x87be8000, heap eager
REGION  START       END         PERM  PAGES  PRESENT  SWAPPED
code    0x40001000  0x400023e2  r-x   2      2        0
rodata  0x40003000  0x40003af8  r--   1      1        0
data    0x40004000  0x40004098  rw-   1      1        0
heap    0x40005000  0x40005000  rw-   0      0        0
guard   0x7fffb000  0x7fffc000  ---   1      0        0
stack   0x7fffc000  0x80000000  rw-   4      4        0
present pages: 8 (32 KB), in swap: 0; page faults resolved: 0
page table: 4 pages (16 KB) = 1 root + 1 level-1 + 2 level-0
a linear table for the same 1 GB would take 262144 entries x 8 bytes = 2048 KB
```

- `PAGES` is how many pages the region covers; `PRESENT` how many are really
  in the page table. For now they match, except for the guard and a lazy heap (§3).
  `SWAPPED` counts the pages in swap (§5): always 0 until swap is turned on.
- `END` is exact to the byte: the shell's code ends at `0x400023e2`, in the
  middle of its second page.
- The first line says how the heap is allocated: `eager` (by `sbrk`), `lazy`
  (§3.3), `managed by swap` (§5), `tracked by the TLB model` (§6),
  `in the base and bounds block` or `a segment` (§7).
- The last two lines are about the page table (§4.3).

`vmmap PID` looks at another process; `vmmap` alone shows the shell.

## 2. The memory API: `sbrk` and `malloc` (ch. 14)

> **In short.** OSTEP ch. 14 (the memory API) and 17 (the free list).
> Files: `kernel/vmspace.c` (`vmsbrk`), `user/umalloc.c`.
> Programs: `mem`, `heap`.

### 2.1 The idea

A program asks for memory with `malloc`, which is a library function, not a
system call. The library in turn asks the kernel to grow the heap with
`sbrk` (or `mmap`, in Linux). GlassOS has the same two halves.

### 2.2 `sbrk`: moving the end of the heap

```c
void *sbrk(long n);   // move the end of the heap by n bytes; returns the old end
```

`vmsbrk` checks that the new end stays between the start of the heap and the
stack guard, then:

- with `n > 0` and **eager** allocation (the default): allocates and maps all
  the new pages at once;
- with `n > 0` and **lazy** allocation (`vm lazy=1`): only moves the end and
  allocates nothing. Pages will arrive at the first access, with a page fault (§3.3);
- with `n < 0`: frees the pages past the new end;
- with `n = 0`: returns the current end without changing it.

Each call produces the event `SBRK pid=.. old=.. new=..` in the trace.

### 2.3 `malloc` and `free`

`user/umalloc.c` is Kernighan and Ritchie's free list, about sixty lines:

- free blocks form a circular list sorted by address; each block starts with
  a 16-byte header (pointer to the next block and size);
- `malloc` picks the first block that is big enough, starting where the
  last search stopped (**next fit**, see §8.1), and splits it, handing the
  program the *tail* of the block;
- `free` puts the block back in the list and joins it with free neighbors
  (**coalescing**);
- if no block is big enough, `morecore` asks the kernel for at least 4 KB with `sbrk`.

The policies of chapter 17 (first, best, worst fit, the order of the list,
coalescing) can be tried with `falloc`, which has the options and the output
of the `malloc.py` simulator (§8).

### 2.4 How to see it

The `mem` program is `mem.c` from chapters 2 and 13: it allocates an integer,
prints its address and increments it every second.

```
glass$ mem 3 & mem 3
(3) address pointed to by p: 0x40004ff0
(4) address pointed to by p: 0x40004ff0
(3) p: 1
(4) p: 1
...
```

Two processes, **the same virtual address**, two different integers: each
has its own address space. The address `0x40004ff0` is at the end of the
heap's first page because `malloc` hands out the tail of the 4 KB block it
got from `sbrk`.

The `heap KB [TOUCH]` program grows the heap by KB kilobytes, writes one byte
every 4 KB in the first TOUCH kilobytes, and prints its own map.

## 3. Page faults (ch. 14 and 21)

> **In short.** OSTEP ch. 14 (common memory errors), 21 (the page fault).
> Files: `kernel/vmspace.c` (`fault`, `userfault`, `vmfault`), `kernel/trap.c`, `kernel/vm.c` (`userpage`).
> Programs: `fault`, `stack`, `heap`.

### 3.1 The idea

A page fault is the trap the hardware raises when translating an address
fails: the page is not in the table, or it lacks the permission needed
(writing to a read-only page), or it lacks the U bit. Chapter 21 explains
that a page fault is not necessarily an error: it is how the operating system
finds out that a page it has not loaded yet is needed. The kernel tells the
two cases apart by looking at the regions.

### 3.2 The decision

`usertrap` hands page faults (`scause` 12, 13, 15) to `userfault`, which
calls `fault()`:

```
               address in a region?
               │no                  │yes
               ▼                    ▼
     segmentation fault      is it the stack guard?
                               │yes              │no
                               ▼                 ▼
                       stack overflow   does the region allow the access?
                                          │no                │yes
                                          ▼                  ▼
                                  protection fault   is the page already there?
                                                      │yes         │no
                                                      ▼            ▼
                                              protection fault   allocate the page,
                                              (PTE bits)         sfence.vma, retry
```

If the page is allocated, `userfault` returns and `usertrapret` takes the
program back **to the same instruction** (`sepc` is not incremented, unlike
for system calls): this time the translation succeeds. Otherwise the kernel
prints the reason and ends the process.

### 3.3 Lazy allocation

With `vm lazy=1`, `sbrk` allocates nothing: the heap grows only as a region.
The first time the program touches a page, the page fault finds the address
inside the `heap` region and allocates the page. This is chapter 21's
**demand zeroing** (Linux does this for the whole heap and stack).

```
glass$ vm lazy=1
glass$ heap 64 8
...
heap    0x40004000  0x40014000  rw-   16     2
present pages: 9 (36 KB); page faults resolved: 2
```

64 KB of heap, only 8 KB touched: 2 pages out of 16. With `heap 65536 0` the
process has 64 MB of heap and not one page more. With `trace on` the events show:

```
@ t=107 cpu=0 SBRK pid=4 old=0x40004000 new=0x40007000
@ t=107 cpu=0 FAULT pid=4 va=0x40004000 region=heap type=lazy
@ t=107 cpu=0 FAULT pid=4 va=0x40005000 region=heap type=lazy
@ t=107 cpu=0 FAULT pid=4 va=0x40006000 region=heap type=lazy
```

**The kernel can cause the "fault" too.** If a program passes `read` or
`wait` a heap buffer it has never touched, the kernel finds the page missing
in `copyout`. There is no trap, because the kernel copies through the
physical address (block 1 handout, §6.8): `userpage` in `kernel/vm.c` calls
`vmfault`, which does the same work as a page fault. In the trace the event
has `from=kernel`.

### 3.4 Errors, explained

The `fault` program makes a bad access on purpose:

| Command | What it does | Kernel message |
|---|---|---|
| `fault null` | reads address 0 | `no region contains this address (segmentation fault)` |
| `fault code` | writes into `main` | `region code is r-x (protection fault)` |
| `fault kernel` | reads `0x80200000`, the kernel | `no region contains this address (segmentation fault)` |
| `fault heap` | reads one page past the end of the heap | `no region contains this address (segmentation fault)` |
| `stack` | recursion, 1 KB per call | `guard page below the stack (stack overflow)` |

Two cases deserve attention:

- **`fault kernel`:** address `0x80200000` is mapped in every page table
  (the RAM gigapage), but without the U bit. The hardware raises a page fault
  because the program is in U-mode; the kernel finds no region.
- **`stack`:** the stack is 16 KB and each call uses about 1 KB: on the
  fifteenth call the write lands in the guard page. Without the guard, the
  stack would silently run down into the heap and corrupt it.

## 4. Paging from the inside: `vtop` (ch. 18 and 20)

> **In short.** OSTEP ch. 18 (paging) and 20 (multi-level tables).
> Files: `kernel/vmspace.c` (`vtop`, `vmmap`), `kernel/vm.c` (`walk`), `kernel/riscv.h`.
> Commands: `vtop PID ADDRESS`, `vmmap`.

### 4.1 The idea

Chapter 18 translates an address by splitting it into a virtual page number
(VPN) and an offset, and looking the VPN up in a table. Chapter 20 splits
the VPN into several parts, one per level, so the parts of the table that are
not needed do not exist. Sv39 has three levels: a 39-bit address is
`VPN[2] | VPN[1] | VPN[0] | offset`, with 9 + 9 + 9 + 12 bits.

### 4.2 `vtop`: the translation step by step

`vtop` redoes the hardware's translation in software and prints each step:

```
glass$ vtop 2 0x7ffffff0
pid 2 (sh), virtual address 0x7ffffff0
  VPN[2] = 1   VPN[1] = 511   VPN[0] = 511   offset = 0xff0
  level 2: table 0x87be8000 [  1] = 0x0000000021ef9c01 V---------  -> table 0x87be7000
  level 1: table 0x87be7000 [511] = 0x0000000021ef8401 V---------  -> table 0x87be1000
  level 0: table 0x87be1000 [511] = 0x0000000021ef80d7 VRW-U-AD--  -> page 0x87be0000
  physical address 0x87be0ff0
```

- Each line is a memory access the hardware makes to translate: three
  accesses for every address, which is why the TLB is needed (lecture 8).
- The bits are `V R W X U G A D`, plus `T S`, two bits the hardware leaves
  to software, which swap uses (§5.2). A PTE with only `V` points to the next
  level's table; one with `R`, `W` or `X` is a **leaf** and points to the page.
- The PTE holds the physical page number shifted by 10 bits:
  `0x21ef80d7 >> 10 << 12 = 0x87be0000`.

Other useful cases:

| Address | What you see |
|---|---|
| `0x40001000` | the code: leaf `VR-XU-AD--` |
| `0x50000000` | no region: entry 128 of the level-1 table is empty, `not valid` |
| `0x80200000` | the kernel: a leaf already at level 2, a **gigapage** without the U bit |

### 4.3 Smaller tables: the numbers

The last lines of `vmmap` count the pages used by the page table and compare
them with a linear table for the same gigabyte of user space (262144 pages ×
8 bytes = 2 MB). Real measurements, with `vm lazy=1`:

| Program | Heap | Present pages | Page table |
|---|---|---|---|
| `heap 4 4` | 4 KB | 8 | 4 pages = 16 KB |
| `heap 4096 4096` | 4 MB, all touched | 1031 | 6 pages = 24 KB |
| `heap 65536 0` | 64 MB, none touched | 7 | 4 pages = 16 KB |
| `heap 65536 65536` | 64 MB, all touched | 16391 | 36 pages = 144 KB |

A level-0 table covers 2 MB (512 pages): the page table grows with the memory
**used**, not with the memory possible. Even with 64 MB in use, 144 KB
against the 2048 KB of a linear table.

## 5. Swapping: mechanisms and policies (ch. 21 and 22)

> **In short.** OSTEP ch. 21 (swapping: the mechanisms) and 22 (the policies).
> Files: `kernel/swap.c`, `kernel/swap.h`, `kernel/replace.c`, `kernel/vmspace.c` (`fault`).
> Commands: `vm frames=N replace=P disk=T seed=S`, `vmstat [PID]`. Programs: `refs`, `wset`.
> Tool: `tools/paging.py`, which `run.sh` calls by itself.

### 5.1 The idea

Up to now every page of the heap had its own frame of physical memory, as long
as there was free memory. Chapter 21 lets the address space be **larger than
physical memory**: pages that do not fit go to a *swap device*, and come back
on a page fault when they are needed. Chapter 22 asks which page to send away
when memory is full: the **replacement policy**.

In GlassOS the limit is set by hand, so a few pages are enough to see
everything happen:

```
glass$ vm frames=3 replace=lru disk=0
memory: lazy=0 (heap pages allocated at the first access)
swap: frames=3 replace=lru disk=0
```

- `frames=N` gives the heap pages of **all** processes N physical frames (at
  most 256). `frames=0` (the default) turns swap off: block 2 works as in §3.
- `replace=` chooses the policy: `fifo`, `lru`, `opt`, `clock`, `random`.
- `disk=T`: each page-in or page-out costs T ticks (§5.7). `seed=S` sets the
  seed of `random`.

Only the heap is managed by swap: code, data and stack stay in memory, so
the counts are those of the program's references, as in the OSTEP homework.
With `frames` > 0 the heap is always lazy: `sbrk` allocates nothing.

At boot:

```
[boot] swap     ch. 21-22 swap device: 1024 slots of 4 KB (4 MB) in RAM; policies: fifo lru opt clock random
```

The "disk" is 4 MB of RAM set aside at boot (`swapslot[]`): a real disk
arrives in block 4. Its slowness is simulated by `disk=T`.

### 5.2 Where a page is: the PTE

A heap page can be in three states. The kernel writes them in the PTE, using
two of the bits RISC-V leaves to software (8 and 9, the `T` and `S` in `vtop`):

| State | PTE | `vtop` |
|---|---|---|
| never touched | 0 | `not valid` |
| in memory (resident) | `TRK` + the frame's PPN; `V` only if it is the "hot" page | `VRW-U-ADT-` or `-RW-U-ADT-` |
| in swap | `SWAP` + the **slot number** in the PPN field; `V` = 0 | `-RW-U-AD-S` |

This is the *present bit* of chapter 21: with `V` = 0 the hardware raises a
page fault and the kernel finds the page's position in the PTE itself, as
the book says (the disk address goes where the PFN would be).

The frames are described by the **frame table** (`frames[]` in
`kernel/swap.h`): for each frame, the process and the page that use it, when
it was loaded (`loaded`), when it was last used (`lastref`) and the `use` bit
for the clock. The policies read only this table.

### 5.3 Seeing every reference: the "hot" page

LRU needs to know **every** time a page is used, but the hardware says
nothing when a translation succeeds. Real hardware sets the A (accessed)
bit, which the clock algorithm reads; to compare GlassOS with
`paging-policy.py` reference by reference, it takes more.

The solution: of each process's resident heap pages, **only one is valid**
in the page table, the "hot" one (`p->hot`). Moving to another page causes a
fault even if the page is in memory. The kernel counts the reference
(**hit**), makes the old page invalid and the new one valid, and the program
goes on. As long as the program stays on the same page, it pays nothing.

It costs a trap each time the program changes page, and gives the exact
sequence of references (the *reference stream*) the OSTEP simulator works on.

### 5.4 The page fault, from swap

`fault()` (§3.2) hands the heap faults to `swapfault()` when swap is on:

```
             PTE has TRK? (the page is in memory)
              │yes                         │no
              ▼                            ▼
   hit: lastref, use = 1           miss: free frame?
   it becomes the hot page          │no                         │yes
                                    ▼                           │
                       repl->pick() chooses a victim            │
                       page-out: content → free slot,           │
                       PTE ← SWAP + slot, frame free            │
                                    └──────────────┬────────────┘
                                                   ▼
                                 PTE has SWAP? page-in: slot → frame, slot freed
                                 otherwise a zero page (demand zero)
                                 PTE ← TRK + frame; it becomes the hot page
                                 disk > 0: the process waits for the disk
```

Each reference gives a `REF` event, each page-out an `EVICT`:

```
@ t=7 cpu=0 REF pid=3 page=0 miss victim=- mem=0
@ t=7 cpu=0 REF pid=3 page=1 miss victim=- mem=0,1
@ t=7 cpu=0 EVICT pid=3 page=0 slot=0
@ t=7 cpu=0 REF pid=3 page=2 miss victim=0 mem=1,2
```

`page` counts the pages from the start of the heap, as `paging-policy.py`
numbers them. `mem` lists the frames in the policy's order (for LRU from
least to most recently used, otherwise in load order). A page of another
process appears as `pid:page`.

The rest of the kernel knows about swap in a few places:

- **`fork`** (`copytree` in `kernel/vm.c`): the child's pages managed by swap
  are copied into new swap slots (`swapdup`). The child brings them in with
  page faults, as needed.
- **`exit` and `exec`**: `swapforget` frees the frames; `freetree` frees the
  slots of the pages in swap.
- **`sbrk` with a negative argument**: `swaprelease` frees frames and slots.
- **`copyin`/`copyout`**: `userpage` calls `vmfault`, which also handles swap.
  If a program does `wait(&status)` with `status` in swap, the kernel brings
  the page in to write the result there.

### 5.5 The policies

The five policies are plugins, like the schedulers of block 1: a
`struct repl_policy { name, pick }` in `kernel/replace.c`. `pick` looks at the
frame table and returns the victim.

| Policy | Victim | OSTEP |
|---|---|---|
| `fifo` | the page loaded first (smallest `loaded`) | §22.3 |
| `lru` | the page used least recently (smallest `lastref`) | §22.5 |
| `opt` | the page that will be used furthest in the future (Belady) | §22.2 |
| `clock` | a hand goes round the frames: with `use` = 1 the page gets a second chance and `use` goes to 0; the first with `use` = 0 is the victim | §22.8 |
| `random` | any page (xorshift generator, `vm seed=N`) | §22.4 |

**OPT needs to know the future.** As SJF did in block 1, the program tells
the kernel in advance: `refs` passes its list of pages with
`sysctl(SC_FUTURE, list, n)`, and `opt_pick` looks for the next use of each
page from the current reference onward. Pages of other processes count as
"never used again". Ties go to the page loaded last, as in
`paging-policy.py`.

### 5.6 The demo: GlassOS against `paging-policy.py`

`refs` touches the pages of its heap in the given order:

```
refs 0,1,2,0,1,3,0,3,1,2,1    the pages, in order (the example of ch. 22)
refs loop 5 4                 pages 0..4, four times (the "looping" workload)
```

`tools/run.sh demos/swap.txt` runs the example of chapter 22 with each
policy and 3 frames. `tools/paging.py` then rebuilds, from the `REF` events,
the output of `paging-policy.py -c` and prints the equivalent command:

```
== Experiment 2: replace=lru frames=3, pid 4 ==
Access: 0  MISS LRU ->          [0] <- MRU Replaced:- [Hits:0 Misses:1]
Access: 1  MISS LRU ->       [0, 1] <- MRU Replaced:- [Hits:0 Misses:2]
Access: 2  MISS LRU ->    [0, 1, 2] <- MRU Replaced:- [Hits:0 Misses:3]
Access: 0  HIT  LRU ->    [1, 2, 0] <- MRU Replaced:- [Hits:1 Misses:3]
Access: 1  HIT  LRU ->    [2, 0, 1] <- MRU Replaced:- [Hits:2 Misses:3]
Access: 3  MISS LRU ->    [0, 1, 3] <- MRU Replaced:2 [Hits:2 Misses:4]
...
FINALSTATS hits 6   misses 5   hitrate 54.55

Same experiment in OSTEP (vm-beyondphys-policy):
  ./paging-policy.py -a 0,1,2,0,1,3,0,3,1,2,1 -p LRU -C 3 -c
```

The results (hit rate, measured):

| Workload | FIFO | LRU | OPT | Clock | Random |
|---|---|---|---|---|---|
| `0,1,2,0,1,3,0,3,1,2,1`, 3 frames | 36.36 | 54.55 | 54.55 | 36.36 | 45.45 |
| `loop 5 4`, 4 frames | 0 | 0 | 60 | 0 | 45 |

- **FIFO, LRU and OPT are identical** to `paging-policy.py`, line by line.
- **Clock** in `paging-policy.py` chooses at random which pages to look at;
  GlassOS has a real hand. On these workloads every page is used again
  before the hand comes back to it, so all the `use` bits are set and clock
  gives the same result as FIFO. Compare the trend, not every reference.
- **Random** uses a different generator: same order of magnitude, different
  choices.
- **The loop** is the case of §22.6: with one page fewer than the loop, LRU
  and FIFO always throw out the page that is needed next (0%), while OPT keeps
  60% and even random does better than LRU.

`vmstat` shows the totals of all processes (since the last `vm frames=` or
`replace=`), and `vmstat PID` those of one process. After the thrashing demo
of §5.7:

```
glass$ vmstat
60 references, 0 hits, 60 misses, hit rate 0.00%
page-ins 54, page-outs 56; frames 0/4; swap slots 0/1024
```

### 5.7 Thrashing and the cost of the disk

With `disk=T`, each page-in and each page-out blocks the process for T ticks
(`BLOCK why=swap` in the trace, `w` in the Gantt), and in the meantime
another process runs. This is §21.3: while one process waits for the disk,
the CPU goes to another one.

`wset N R` is a job with a working set of N pages: it goes round them R
times, using one tick of CPU per page. `demos/thrashing.txt` starts two of
them, with 3 pages each, under round robin:

```
vm frames=6 replace=lru disk=2      the two working sets fit: 6 pages
wset 3 10 & wset 3 10
vm frames=4                         they do not fit: 4 frames for 6 pages
wset 3 10 & wset 3 10
```

| Frames | Hit rate | Both finish at | CPU used |
|---|---|---|---|
| 6 | 90% (only the first 3 references are misses) | t = 60 | 60 ticks |
| 4 | 0%: every reference is a miss | t = 170 | 60 ticks |

With 4 frames the two jobs keep taking pages from each other: each page
brought in is thrown out before it is used again. The CPU work is the same,
but the time almost triples and is spent waiting for the disk. This is
**thrashing** (§22.10): the working sets of the running processes do not fit
in memory. The remedies in the book are to run fewer processes
(*admission control*) or to buy memory: here, `wset 3 10` alone with 4
frames goes back to 90%.

## 6. The TLB (ch. 19)

> **In short.** OSTEP ch. 19 (paging: faster translations, the TLB).
> Files: `kernel/tlb.c`, `kernel/swap.c` (`swapfault`), `kernel/proc.c` (`scheduler`), `kernel/vm.c` (`kvmuse`).
> Commands: `vm tlb=N tlbreplace=P asid=0|1`, `vmstat`. Programs: `tlb`, `wset`.

### 6.1 The idea

`vtop` (§4.2) shows the price of paging: each address costs three memory
accesses to the page table before the access itself. The **TLB** is a small
cache of translations inside the CPU: on a hit the translation is immediate,
on a miss the page table is walked and the translation goes into the TLB,
replacing another one.

On RISC-V the TLB is **managed by the hardware** (OSTEP §19.3): on a miss the
CPU itself walks the Sv39 table, as x86 does. The kernel has only one duty: when
it changes a PTE or the page table, it must tell the CPU that the old
translations are no longer good, with the `sfence.vma` instruction. GlassOS
does it after every change to a PTE (page faults, `sbrk`, swap) and in
`kvmuse`, at every context switch: GlassOS does not use the ASID field of
`satp`, so a switch flushes the whole TLB.

### 6.2 Why a model, and how it sees the accesses

The TLB that QEMU emulates cannot be observed: no instruction says whether
a translation hit or missed, and QEMU's timings have nothing to do with a
real CPU (the chapter's homework measures times on a real machine). So
GlassOS has a **software model** of a TLB, in `kernel/tlb.c`, for the
heap pages (like a data TLB: code and stack are not counted).

The model sees the accesses with the trick of swap (§5.3): of each process's
heap pages only the "hot" one is valid, so every change of page faults and
`swapfault()` calls `tlbref()`. Accesses in a row to the same page are always
hits, because the entry has just been used: counting the changes of page is
enough.

To stay exact the model keeps one rule: **a valid hot page is always in the
TLB**. When an entry leaves the TLB (replacement, flush, page-out), its page
stops being valid in the page table, so the next access to it faults and the
model counts a miss.

```
glass$ vm tlb=8
memory: lazy=0 (heap pages allocated at the first access)
swap: frames=0 (no limit: swap off) replace=fifo disk=0
tlb: 8 entries, replace=lru, asid=0 (flush on every context switch)
```

- `tlb=N`: entries of the model (at most 64; 0 = off, the default).
- `tlbreplace=lru|fifo|random`: who leaves when the TLB is full (§19.7).
- `asid=0|1`: whether the entries carry the process's ASID (§6.5).

At boot:

```
[boot] tlb      ch. 19    software TLB model, off: up to 64 entries, lru fifo random, asid
```

### 6.3 Spatial locality: the array of §19.2

The book's example walks an array of 10 integers on 16-byte pages. `tlb
array N SIZE OFF` does the same with 4 KB pages: scaling everything by 256,
the elements become 1024 bytes and the array starts 1024 bytes into a page.

```
glass$ tlb array 10 1024 1024
array of 10 elements of 1024 bytes, from byte 1024 of page 0
  a[0]  page 0  miss
  a[1]  page 0  hit
  a[2]  page 0  hit
  a[3]  page 1  miss
  ...
  a[7]  page 2  miss
  a[8]  page 2  hit
  a[9]  page 2  hit
 pages  accesses  misses  hit rate  memory accesses per access
     3        10       3   70.00%     1.90
```

Miss, hit, hit, miss, hit, hit, hit, miss, hit, hit: 70%, as in the book.
The last column is the cost: each access is one memory access, plus three
for each miss (the walk). Without the TLB it would be 4.

### 6.4 The size of the TLB: the homework of ch. 19

The homework measures, on a real machine, the time per access as the
number of pages touched grows: when the pages exceed the TLB entries the time
jumps. `tlb sweep MAX R` does the same, counting misses instead of
nanoseconds: one int per page, R rounds after a warm-up round, for 1, 2,
4, ... MAX pages.

With `vm tlb=8` (measured):

| Pages | LRU hit rate | Random hit rate |
|---|---|---|
| 1, 2, 4, 8 | 100% | 100% |
| 16 | 0% | 18% |
| 32 | 0% | 2% |
| 64 | 0% | 0% |

- The step is at the size of the TLB: that is how the homework finds it.
- With LRU, as soon as the pages exceed the entries the hit rate drops to
  0: it is the **looping** workload of §5.6, where LRU always throws out the
  page that is needed next. Random degrades more gently. OSTEP §19.7
  mentions exactly this case.

### 6.5 Context switches and ASIDs

The TLB holds translations of one address space: page 0 of the heap of
process 3 and page 0 of process 4 have the same VPN and different frames. OSTEP
§19.5 gives two solutions: flush the TLB at every switch, or tag each entry
with an **ASID** (address space identifier). With `asid=0` the model flushes
at every switch (event `TLBFLUSH`); with `asid=1` an entry is good only for
the process with its ASID (in GlassOS, the pid).

`demos/tlb.txt` runs two `wset 4 20` (4 pages each, one page per tick) under
round robin:

| Configuration | Hit rate of each job |
|---|---|
| `tlb=8 asid=0`, `q=1` | 0%: each tick a switch, each switch a flush |
| `tlb=8 asid=0`, `q=10` | 60%: one flush every 10 ticks, then 4 misses to refill |
| `tlb=8 asid=1`, `q=1` | 95%: the 8 pages of both fit, only the first 4 misses |
| `tlb=4 asid=1`, `q=1` | 0%: ASIDs do not make room, 8 pages in 4 entries |

`vmstat` sums up:

```
glass$ vmstat
TLB 160 lookups, 152 hits, 8 misses, hit rate 95.00%
context switches 164, TLB flushes 0
```

### 6.6 Swap and TLB together

When swap sends a page out, the translation in the TLB is no longer good:
`evict()` calls `tlbinval()` (on a multiprocessor this would be a *TLB
shootdown*). The same happens when `sbrk` shrinks the heap and when a
process ends.

The two can be on together (`vm frames=3 tlb=4`). The counts are different:
swap counts the references of the program, the TLB also counts the
accesses after a flush. For example, with `disk=1` the process waits for the
disk, the shell runs, and on its return the TLB has been flushed: one more
TLB miss on the same page, while for swap it is still the same reference.

| Event | When |
|---|---|
| `TLB pid= page= hit` / `miss victim=pid:page\|-` | every lookup of the model |
| `TLBFLUSH pid=` | flush at a context switch (`asid=0`) |
| `TLBPOLICY size= replace= asid=` | at `vm tlb=` |

## 7. Base and bounds and segmentation (ch. 15 and 16)

> **In short.** OSTEP ch. 15 (address translation: base and bounds) and 16 (segmentation).
> Files: `kernel/seg.c`, `kernel/seg.h`, `kernel/exec.c`, `kernel/vmspace.c` (`vmsbrk`, the messages).
> Commands: `vm seg=off|bb|on asize=KB`, `segs [PID]`, `xlate PID ADDR`, `compact`. Programs: `seginfo`, `hold`.

### 7.1 The idea, and how GlassOS does it with paging

Chapter 15 relocates a whole process with two registers: each address is
translated as `physical = virtual + base`, after checking that
`virtual < bounds`. Chapter 16 gives each **segment** (code, heap, stack)
its own pair of registers: the segments can sit anywhere in memory, the
free space between heap and stack takes no physical memory, and each
segment has its own permissions.

The MMU of RISC-V only does paging: it has neither base and bounds
registers nor a segment table. GlassOS gets the same behaviour with
paging. Each segment receives a block of **contiguous** physical memory,
and its pages are mapped in order, so that

```
physical address = base + (virtual address - start of the segment)
```

exactly as the base register would compute it. Past the size of the segment
there is no mapping: the access faults, which is the bounds check. The page
table here only reproduces what the hardware of ch. 15-16 would compute,
and `xlate` shows it, address by address.

The blocks come from the **segment memory**: 1 MB of contiguous RAM set
aside at boot, given out first fit (the first hole big enough) unless
`vm fit=` chooses another policy (§8.6):

```
[boot] seg      ch. 15-17 segment memory 0x87aff000-0x87bff000 (1024 KB) for base and bounds and segments
```

`vm seg=` applies to the programs started afterwards: the shell keeps using
paging. Segments do not mix with swap and the TLB model (`frames` and `tlb`
must be 0).

### 7.2 Base and bounds

```
glass$ vm seg=bb asize=64
segments: base and bounds, address space 64 KB (asize=)
glass$ seginfo
pid 3 (seginfo): base and bounds
  base 0x87aff000  bounds 0x10000 (64 KB)  virtual 0x40000000-0x40010000
-- main (code)
pid 3 (seginfo), virtual address 0x40001a08
  offset = 0x40001a08 - 0x40000000 = 0x1a08  < bounds 0x10000: ok
  physical = base 0x87aff000 + 0x1a08 = 0x87b00a08
  page table: 0x87b00a08 (the same)
...
-- 1 MB into the address space
pid 3 (seginfo), virtual address 0x40100000
  offset = 0x40100000 - 0x40000000 = 0x100000  >= bounds 0x10000: out of bounds, exception
```

- The address space is `asize` KB (64 by default, at most 1024): the code at
  the bottom, the stack at the top (`0x40010000`), the heap in between, as
  in Figure 15.1. User space starts at `0x40000000`, so the offset is
  `virtual - 0x40000000`: for the book's process it would start at 0.
- **The free space costs memory.** `vmmap` counts it:

  ```
  glass$ heap 16 16
  ...
  base and bounds: 16 pages allocated, 5 of them in no region (unused: page 0, the free space between heap and stack)
  ```

  This is the waste that ch. 15.5 points out and that leads to segmentation.
- **No protection inside the block.** Everything is mapped `rwx`: `fault heap`
  reads past the end of the heap and `fault code` writes into `main`, and
  both say `still alive?`. There is no guard page below the stack either:
  a stack overflow would run silently into the heap. Only addresses past the
  bounds are caught.
- The heap cannot grow past the stack: `heap 64 64` fails, because the
  whole address space is 64 KB.

### 7.3 Segmentation

```
glass$ vm seg=on
glass$ seginfo
pid 7 (seginfo): segmentation
SEGMENT  VIRTUAL                BASE        SIZE    GROWS     PROT
code     0x40001000-0x40003000  0x87aff000    8 KB  positive  r-x
heap     0x40003000-0x40005000  0x87b05000    8 KB  positive  rw-
stack    0x7fffc000-0x80000000  0x87b05000   16 KB  negative  rw-
```

This is the segment table of Figures 16.3-16.5. The code segment holds
code and read-only data, the heap segment holds the data and the heap (it
grows with `sbrk`), the stack segment the stack, which **grows negative**:
its base is the physical address of its top, and an address inside it has a
negative offset from the top:

```
pid 7 (seginfo), virtual address 0x7fffff3c
  segment stack, grows negative: offset = 0x7fffff3c - 0x80000000 = -0xc4, |offset| <= size 0x4000
  physical = base 0x87b05000 - 0xc4 = 0x87b04f3c
```

The book chooses the segment with the top bits of the address; GlassOS
looks for the segment whose range contains it, which gives the same result.

Here the bounds and the permissions work:

| Program | Base and bounds | Segmentation |
|---|---|---|
| `fault heap` | `read 0`, `still alive?` | `in no segment, or beyond its size (segmentation fault)` |
| `fault code` | the write succeeds | `segment code is r-x (protection fault)` |
| `stack` | would run into the heap | `below the stack segment (stack overflow)` |

The free space between heap and stack now takes no memory at all. It is
also where the name "segmentation fault" comes from: an access outside every
segment.

### 7.4 A segment that grows, and external fragmentation

`sbrk` makes the heap segment grow (`segsbrk`). If the pages right after its
block are free, it grows in place; otherwise the kernel looks for a hole big
enough, copies the segment there and changes its base (event `SEGMOVE`):
the process does not notice, only its translation changes. If no hole is
big enough, `sbrk` fails (event `SEGFAIL`), **even if the free memory as a
whole would be enough**. This is **external fragmentation** (ch. 16.6).

`demos/segmentation.txt` shows it with `hold KB T W`, which waits W ticks,
takes KB of heap and keeps them for T ticks. Four processes take 200 KB each,
two of them exit after 10 ticks, and at t=30 a fifth asks for 300 KB:

```
pid 14: sbrk(300 KB) failed: no hole is big enough
segment memory 0x87aff000-0x87bff000: 256 pages of 4 KB, first fit
  0x87aff000  jjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjj.......
  0x87b3f000  ..................................................llllllllllllll
  0x87b7f000  lllllllllllllllllllllllllllllllllllllllllll.....................
  0x87bbf000  ....................................nnnnnnn.....................
  ...
free: 540 KB in 3 holes, the largest 228 KB
```

Each character is a page: the letter is the process (`a` = pid 1, `j` = pid
10), `.` is free. There are 540 KB free, but the largest hole is 228 KB.

**Compaction** (`compact`, or `hold ... compact`) moves all the blocks
towards the start of the segment memory, so that the free space becomes a
single hole. For each block it copies the memory and changes the base:

```
pid 14: compaction: 64 pages moved
pid 14: 300 KB of heap
  0x87aff000  jjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjlllllll
  0x87b3f000  llllllllllllllllllllllllllllllllllllllllllllllllllnnnnnnnnnnnnnn
  0x87b7f000  nnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnn
  0x87bbf000  nnnn............................................................
free: 240 KB in 1 hole, the largest 240 KB
```

64 pages copied to satisfy one request: compaction works, but it is
expensive, and the book suggests better placement policies instead
(first fit, best fit, worst fit: §8).

### 7.5 Fork, exec and exit

- `exec` builds the program with ordinary pages, then `segconvert` gives
  each segment its block, copies the pages there and frees the old ones.
  If a block does not fit, `exec` fails and the old program stays.
- `fork` of a segmented process does the same for the child: same virtual
  addresses (`mem & mem` prints the same address), different blocks.
- The blocks belong to a page table: `uvmfree` frees them (`segfreeall`)
  when the process ends or changes program. `freetree` does not hand pages of
  the segment memory back to `kalloc`.

| Event | When |
|---|---|
| `SEGMOVE pid= seg= from= to= pages=` | a segment moves (heap growth or compaction) |
| `SEGFAIL ... pages= free= largest=` | no hole is big enough |
| `COMPACT pages=` | after a compaction: the pages moved |

## 8. Free-space management (ch. 17)

> **In short.** OSTEP ch. 17 (free-space management).
> Files: `user/falloc.c`, `user/umalloc.c`, `kernel/seg.c` (`arenaalloc`). Demo: [`demos/freespace.txt`](../demos/freespace.txt).
> Commands: `vm fit=first|best|worst|next`. Programs: `falloc`, `hold ... show`.

### 8.1 The idea, and the three allocators of GlassOS

Whoever hands out memory of **variable size** must keep track of the free
pieces, choose which one to use for each request, and put back together the
ones that are given back. If it chooses badly the free memory breaks into
pieces too small to be used: **external fragmentation**. Chapter 17 studies
the policies (best, worst, first and next fit), the order of the list and
coalescing.

GlassOS has three allocators, and only two have this problem:

| Allocator | What it hands out | Free space | Policy |
|---|---|---|---|
| `kalloc` (kernel) | pages of 4 KB, all the same | a list of pages | the first in the list: any page will do, so no external fragmentation |
| `malloc` (`user/umalloc.c`) | bytes, in units of 16, inside the heap | a circular list sorted by address, inside the free blocks | **next fit**, with splitting and coalescing (K&R) |
| segment memory (`kernel/seg.c`) | blocks of contiguous pages for segments | the holes between the blocks | `vm fit=first\|best\|worst\|next` (§8.6) |

`malloc` is the allocator of Kernighan and Ritchie: `freep` remembers where
the last search stopped, and the next one starts from there. This is
**next fit**: the searches spread over the whole list instead of always
going through the small pieces left at its start.

### 8.2 `falloc`: a free list in real memory

To try the policies of chapter 17 GlassOS has `falloc`, a user program that
manages a heap taken with `sbrk` with the options and the output of the
homework's simulator, `malloc.py`:

```
falloc [-S size] [-b base] [-H header] [-a align] [-p BEST|WORST|FIRST]
       [-l ADDRSORT|SIZESORT+|SIZESORT-|INSERT-FRONT|INSERT-BACK] [-C]
       -A +10,-0,+20,...      the operations, as malloc.py -A
   or  -n ops [-r range] [-P percent] [-s seed]    random operations
```

The difference from the simulator is that the memory is real:

- the heap is `S` **units of 16 bytes**; addresses are printed as
  `base` + unit, so that they match `malloc.py`;
- the free list lives **inside the free memory**, as in §17.2: each free
  chunk starts with a `struct node { size, next }`, and a unit of 16 bytes
  is exactly the room for one node. The list costs no extra memory;
- with `-H` greater than 0 each allocated chunk starts with a
  `struct header { size, magic }` (Figure 17.2): `free` reads the size there
  and checks the magic number, so a wrong pointer is refused. With `-H 0`
  the sizes are kept in a table, as `malloc.py` does;
- the data of each chunk is filled with `0xa5`, and `free` checks that it is
  still there: if the free list had overwritten an allocated chunk, it would
  show.

An allocation goes through the list counting the elements it looks at,
chooses a chunk with the policy, and **splits** it: the rest stays in the
list in the same place, or the chunk leaves the list if it fits exactly. A
`free` puts the chunk back in the order chosen with `-l` and, with `-C`,
merges the neighbors in the list that are also neighbors in memory.

The output is the same as `malloc.py -c`, line by line: we compared ten
configurations (the three policies, the five orders of the list, with and
without coalescing, headers and alignment). Each run ends with the command
to repeat it in the simulator:

```
Same operations in OSTEP (vm-freespace):
  ./malloc.py -S 100 -b 1000 -H 0 -a -1 -p BEST -l ADDRSORT -A +10,+20,+5,-1,+15,-0,+3,-2,+30,+8,-4,+2 -c
```

### 8.3 Best, worst and first fit on the same operations

The demo runs the same 12 operations on a heap of 100 units with the three
policies. The first four are the same for all; the differences start with
`Alloc(15)`, when the list holds a chunk of 20 and one of 65:

```
policy BEST:  ptr[3] = Alloc(15) returned 1010 (searched 2 elements)
              Free List [ Size 2 ]: [ addr:1025 sz:5 ][ addr:1035 sz:65 ]
policy WORST: ptr[3] = Alloc(15) returned 1035 (searched 2 elements)
              Free List [ Size 2 ]: [ addr:1010 sz:20 ][ addr:1050 sz:50 ]
policy FIRST: ptr[3] = Alloc(15) returned 1010 (searched 1 elements)
              Free List [ Size 2 ]: [ addr:1025 sz:5 ][ addr:1035 sz:65 ]
```

Best fit takes the smallest chunk that is big enough, worst fit the
largest, first fit the first one it finds. Best and worst must look at the
whole list; first fit stops early. At the end:

| Policy | Last allocation (`Alloc(2)`) | Final free list |
|---|---|---|
| BEST | 1008, the exact chunk of 2 | 4 chunks: 3, 2, 5, 35 |
| WORST | 1083, cut from the largest | 5 chunks: 10, 12, 5, 3, 15 |
| FIRST | 1000, cut from the first chunk | 5 chunks: 1, 7, 5, 5, 27 |

Worst fit keeps no large chunk: by always cutting the largest, it
consumes exactly the chunks that would serve a large request.

### 8.4 Coalescing

Without coalescing, memory given back stays in pieces. With 30 units,
three allocations of 10 and three frees:

```
falloc -S 30 -p FIRST -A +10,+10,+10,-0,-1,-2,+25
Free List [ Size 3 ]: [ addr:1000 sz:10 ][ addr:1010 sz:10 ][ addr:1020 sz:10 ]
ptr[3] = Alloc(25) returned -1 (searched 3 elements)
```

All the memory is free, but the request for 25 fails: three chunks of 10
are not one of 30. With `-C` each `free` merges the chunk with its
neighbors:

```
Free(ptr[1])            Free List [ Size 1 ]: [ addr:1000 sz:20 ]
Free(ptr[2])            Free List [ Size 1 ]: [ addr:1000 sz:30 ]
ptr[3] = Alloc(25) returned 1000 (searched 1 elements)
```

Coalescing is easy when the list is sorted by address (`ADDRSORT`): the
neighbors in memory are also neighbors in the list, so one look at the next
element is enough. With another order the merge does not see them.

### 8.5 1000 random operations

The demo then runs 1000 random operations (sizes from 1 to 30, half
allocations and half frees) on a heap of 1000 units. The random numbers
come from `falloc`'s own generator, so they are not the ones of
`malloc.py -s`: these runs are compared between policies, not with the
simulator.

| `falloc -S 1000 -n 1000 -r 30` | Failed | Elements searched per allocation | Free list at the end |
|---|---|---|---|
| `-p BEST` | 35 of 531 | 105 | 188 chunks, 663 units free, the largest 20 |
| `-p WORST` | 418 of 709 | 182 | 281 chunks, **1000** units free, the largest 7 |
| `-p FIRST` | 58 of 531 | 98 | 276 chunks, 938 units free, the largest 20 |
| `-p BEST -C` | 14 of 531 | 8 | 16 chunks, 281 units free, the largest 74 |
| `-p WORST -C` | 18 of 531 | 11 | 22 chunks, 311 units free, the largest 31 |
| `-p FIRST -C` | 12 of 531 | 5 | 25 chunks, 184 units free, the largest 28 |
| `-p FIRST -l SIZESORT- -C` | 380 of 690 | 111 | 263 chunks, 1000 units free, the largest 7 |

(The number of allocations changes when many fail, because a random `free`
can only free what is allocated.)

- Without coalescing the list fills with small pieces: hundreds of chunks,
  and every allocation goes through about a hundred of them.
- Worst fit without coalescing is the worst case: at the end **all** the
  heap is free, in 281 pieces of at most 7 units, and 418 requests have
  failed. It is pure external fragmentation.
- Coalescing changes everything: about 20 chunks, few failures, and searches
  of 5-11 elements. With coalescing the three policies are close.
- Coalescing needs the list sorted by address. With `SIZESORT-` the
  neighbors in memory are almost never neighbors in the list, and the
  result is like having no coalescing. And first fit on a list sorted by
  decreasing size takes the largest chunk: it *is* worst fit.

### 8.6 The policies in the kernel: `vm fit=`

The segment memory of §7 is also an allocator of variable size, and
`vm fit=first|best|worst|next` chooses its policy (`SC_SEGFIT`, Appendix B).
`arenaalloc` builds the list of holes in address order and chooses one;
next fit starts from the first hole after the end of the previous
allocation.

The demo builds the same situation for every policy. Five `hold`s take
their heap at t=1..5 (200, 220, 200, 100 and 88 KB); those of 220 and 100 KB
exit after 10 ticks, leaving a hole of 224 KB and one of 104 KB (the heap
has one more page than requested). At t=20 a process asks for 80 KB, at
t=30 another for 220 KB:

```
vm seg=on fit=best
hold 200 60 1 & hold 220 10 2 & hold 200 60 3 & hold 100 10 4 & hold 88 60 5 & hold 80 60 20 show & hold 220 0 30 show
```

| `vm fit=` | Where the 80 KB go | Free after them | 220 KB at t=30 |
|---|---|---|---|
| `first` | the hole of 224 KB, the first | 316 KB in 6 holes, the largest 140 | `sbrk(220 KB) failed: no hole is big enough` |
| `best` | the hole of 104 KB, the smallest that fits | 316 KB in 6 holes, the largest **224** | `220 KB of heap` |
| `worst` | the hole of 224 KB, the largest | the largest 140 | fails |
| `next` | the hole of 224 KB, the first after the last allocation | the largest 140 | fails |

The free memory is the same, 316 KB, in all four cases; what changes is
*how* it is cut. Best fit keeps the large hole whole and leaves a sliver of
20 KB instead. This is not a general victory: with other requests
(question 28) best fit loses, and the chapter's point is that no policy is
the best for every sequence.

The map letters are `'a' + (pid-1) % 26`: after `z` they start again from
`a`.

## 9. Review questions

1. What is the difference between a region and a page present in the page table? How can there be one without the other?
2. Why, after a resolved page fault, does the program repeat the same instruction, while after a system call it continues from the next one?
3. `fault kernel` reads an address that is mapped in the process's page table. Why is there a page fault anyway?
4. What would happen to the stack without the guard page?
5. With lazy allocation, a program passes `read()` a heap buffer it has never touched. Who allocates the page, and how?
6. Why does `mem & mem` print the same address in both processes?
7. How many memory accesses does it take to translate an address in Sv39? And a kernel address?
8. With `heap 65536 65536` the page table takes 36 pages. Where does the number 36 come from?
9. With swap on, a heap page that is in memory can still cause a page fault. When, and why does GlassOS do it on purpose?
10. Where does the kernel write the position in swap of a page that is not in memory? Why can it use that field?
11. On `refs loop 5 4` with 4 frames LRU gets 0% hits and random 45%. Why does the "smarter" policy do worse?
12. Why can OPT not be used in a real system? How does GlassOS manage to run it?
13. In the thrashing demo the CPU used is the same with 6 and with 4 frames, but the time almost triples. Where does the time go, and what could the operating system do about it?
14. In the array example the hit rate is 70%. What would it be with elements of 2048 bytes? And with the array starting at the beginning of a page?
15. Why does `tlb sweep` find the size of the TLB? Why does the step look sharper with LRU than with random?
16. The real kernel flushes the TLB at every context switch (`kvmuse`). What would it take to avoid it, and what would change in the demo of §6.5?
17. With `asid=1` and 4 entries, two `wset 4 20` get 0%. Why don't the ASIDs help?
18. When swap sends a page out, why must its translation leave the TLB? What would happen otherwise?
19. With base and bounds, `fault code` writes into `main` and the process goes on. Why? Which mechanism of chapter 16 stops it?
20. With `vm seg=bb asize=64`, `vmmap` of `heap 16 16` says that 5 of the 16 pages are in no region. What are they, and why does segmentation not waste them?
21. Translate by hand the address `0x7ffff000` with the segment table of §7.3. Why is the offset negative?
22. In the fragmentation demo there are 540 KB free and a request for 300 KB fails. How is it possible? What does compaction cost?
23. When the kernel moves a segment (`SEGMOVE`), what changes for the process, and what does not?
24. `kalloc` also keeps a free list, but it never has external fragmentation. Why? Where is the free list of `falloc` kept, and how much memory does it cost?
25. In §8.3 `Alloc(15)` searches 2 elements with best and worst fit and 1 with first fit. Why? Which policy keeps the large chunks for later?
26. In §8.4 30 units are free and `Alloc(25)` fails. Why? Why is coalescing simple with `ADDRSORT` and almost useless with `SIZESORT-`?
27. Without coalescing, worst fit ends with the whole heap free and 418 failed requests. How is it possible?
28. In §8.6 best fit is the only one that satisfies the request of 220 KB. Find holes and requests for which best fit fails and first fit does not.
29. `malloc` in `umalloc.c` uses next fit. What does it gain compared with first fit, and what can it lose?

<details>
<summary><b>Answers</b></summary>

1. The region says what the program *may* use; the page table what is
   *present now*. With lazy allocation a heap page is in the region but not
   in the table until it is touched. The opposite does not happen: every
   present page belongs to a region.
2. A system call is an instruction that was executed (`ecall`): repeating it
   would redo the call, so `sepc` moves on by 4. A page fault interrupts an
   instruction that did not complete: after allocating the page it must run
   again, so `sepc` stays as it is.
3. The kernel's gigapage has no U bit: in U-mode the hardware refuses the
   access with a page fault. The kernel finds no region containing the
   address and ends the process.
4. The recursion would run down into the free space and, with a big heap,
   into the heap, overwriting data with no error at all. With the guard, the
   first access past the stack is a recognizable page fault.
5. The kernel, in `copyout`: `userpage` finds the page missing, sees that the
   running process is the right one and calls `vmfault`, which does the same
   work as a page fault (event `FAULT ... from=kernel`).
6. Each has its own page table: the same virtual address maps to two
   different physical pages. Both run the same program, with the same layout,
   and `malloc` makes the same choices.
7. Three, one per level, plus the access to the data itself. For a kernel
   address one is enough, because the leaf is already at level 2 (a gigapage).
8. 1 root + 1 level-1 table + 34 level-0 tables. Each level-0 table covers
   2 MB. The heap goes from `0x40004000` to `0x44004000`: 64 MB that, starting
   16 KB after the beginning of a table, touch 33 of them (the first is shared
   with the code). The thirty-fourth is the stack's, at the top of user space.
9. When the program moves to another resident page: only the "hot" page is
   valid, so touching any other one faults. The kernel counts the reference
   (a hit) and moves the hot page. It does this to see every reference, which
   LRU and the comparison with `paging-policy.py` need: the hardware says
   nothing when a translation succeeds.
10. In the PTE itself: the `SWAP` bit is set, `V` is clear, and the slot
    number goes in the PPN field. With `V` = 0 the hardware ignores the rest of
    the PTE, so the kernel can use it as it likes (OSTEP §21.2).
11. In the loop each page is needed again exactly when it is the oldest:
    LRU (and FIFO) throw out precisely the page that will be needed next.
    Random sometimes throws out a page that is needed later, and keeps some hits.
12. It needs to know the future references. GlassOS asks the program for
    them in advance (`SC_FUTURE`), as SJF did with job lengths in block 1:
    `refs` knows its list. A real program does not know it, so OPT is used
    only as a yardstick for the other policies.
13. Waiting for the disk: every reference is a miss, and each miss costs a
    page-out and a page-in (2 ticks each). The two working sets (6 pages) do
    not fit in 4 frames. The system can run fewer processes at once
    (admission control: one `wset` alone gets 90%), or have more memory.
14. With 2048-byte elements there are 2 per page: `tlb array 10 2048 1024`
    touches 5 pages, 5 misses out of 10, 50%. With the array at the start of
    a page (`OFF` = 0) the 10 elements of 1024 bytes fill pages 0 and 1 and
    half of 2: still 3 misses, 70%. The bigger the elements, the less
    spatial locality.
15. As long as the pages fit in the TLB, after the warm-up round there are
    no misses; as soon as they are more than the entries, the pages
    compete. With LRU and a loop each page is thrown out just before it is
    needed again, so the hit rate falls from 100% to 0 in one step; random
    sometimes keeps a page that is needed, and falls gradually.
16. It would have to put an ASID in `satp` (RISC-V has a 16-bit field
    for it) and use `sfence.vma` with that ASID only when a page of that
    process changes. In the demo it is the case `asid=1`: the hit rate goes
    from 0% to 95%.
17. The two jobs together touch 8 pages, and the TLB has 4 entries: with
    ASIDs the entries are no longer flushed, but they are still not enough.
    With LRU and two loops in turn each entry is replaced before it is used
    again.
18. Because the frame is freed and reused for another page: an entry
    still in the TLB would let the process read and write that frame, now
    someone else's page. That is why `evict()` calls `tlbinval()`, and the
    real kernel does `sfence.vma`.
19. Base and bounds protect only the edges of the address space: inside
    the block every address is valid and everything is writable, code
    included. Segmentation gives each segment its own permissions (protection
    bits, ch. 16.5): the code segment is `r-x`, and the write is a
    protection fault.
20. They are page 0 of the address space, which no program uses (the code
    starts at `0x40001000`), and the free space between the heap and the
    stack (4 pages): base and bounds allocate the whole address space, used
    or not. With
    segmentation the free space is between two segments and takes no
    physical memory.
21. `0x7ffff000` is in the stack segment (`0x7fffc000-0x80000000`). The stack
    grows negative: offset = `0x7ffff000 - 0x80000000` = -`0x1000`, and
    `0x1000` is within the size `0x4000`. Physical = base `0x87b05000` -
    `0x1000` = `0x87b04000`. The base of the stack is its top, and the
    addresses inside it lie below it.
22. The 540 KB are split into three holes, the largest 228 KB: a segment
    needs **contiguous** memory, so none of them can hold 300 KB. This is
    external fragmentation. Compaction copies 64 pages (256 KB) and updates
    the bases and the page tables of the processes moved.
23. For the process nothing visible changes: the virtual addresses, and so
    its pointers, stay the same. The base of the segment changes, and with
    it the physical address of every page (the PTEs). This is what makes
    relocation possible (ch. 15.3).
24. `kalloc` hands out pages that are all the same size: any free page
    satisfies any request, so the free memory is never "in the wrong
    pieces". External fragmentation needs requests of variable size. The free
    list of `falloc`, like that of `malloc`, lives inside the free chunks
    themselves (a `struct node` at the start of each one): it costs no extra
    memory, and this is why a unit (16 bytes) is the smallest chunk.
25. Best and worst fit must look at the whole list to know which chunk is
    the smallest or the largest; first fit stops at the first that is big
    enough, here the first one. Best fit keeps the large chunks, because it
    uses the smallest that is enough; worst fit is the one that consumes
    them.
26. The memory is free, but in three chunks of 10 that the list keeps
    separate: no chunk has 25 units. With the list sorted by address the
    neighbors in memory are adjacent in the list, and one look at the next
    element finds them. With `SIZESORT-` two neighbors in memory are almost
    never next to each other in the list, so they are not merged.
27. Worst fit always cuts the largest chunk: the large chunks become many
    middle chunks, then many small ones. Without coalescing the pieces given
    back are never put together again: at the end there are 281 chunks of at
    most 7 units. All the heap is free, but a request for 8 units fails: it
    is external fragmentation in its purest form.
28. For example a hole of 200 KB followed by one of 150 KB, and the requests
    100, 100, 150.
    Best fit: the first 100 goes in the hole of 150 (50 left), the second in
    the one of 200 (100 left), and 150 finds no hole. First fit: 100 and 100
    both in the hole of 200, and 150 goes in the hole of 150. Best fit leaves
    slivers that are too small; no policy wins on every sequence.
29. The searches start where the previous one stopped, so they do not always
    go through the small pieces left at the start of the list, and the
    allocations spread over the whole heap: the searches are shorter. It can
    lose because it also cuts the large chunks at the end of the heap, which
    first fit would leave whole.

</details>

## Appendix A. New and changed files

| File | What changes |
|---|---|
| `kernel/vmspace.c` | **new**: regions, page faults, `sbrk`, `vmmap`, `vtop`, the `lazy` key |
| `kernel/swap.c`, `kernel/swap.h` | **new**: frame table, swap device, `swapfault`, page-in and page-out, the swap keys |
| `kernel/replace.c` | **new**: the replacement policies `fifo`, `lru`, `opt`, `clock`, `random` |
| `kernel/tlb.c` | **new**: the TLB model: lookup, replacement, flush, ASIDs, the TLB keys |
| `kernel/seg.c`, `kernel/seg.h` | **new**: segment memory, base and bounds, segments, growth, compaction, `segs` and `xlate`; the placement policies first, best, worst and next fit (`arenaalloc`, the `fit` key) |
| `kernel/proc.h` | `struct region`, `rg[NREGION]` and `nfaults` in `struct proc`; the hot page, the counters and the future references for swap |
| `kernel/exec.c` | builds the regions from the ELF segments; frees the frames of the old image; with base and bounds the stack goes to the top of the block, then `segconvert` |
| `kernel/proc.c` | `kfork` copies the regions and the segments; `freeproc` frees the frames; `scheduler` calls `tlbswitch` |
| `kernel/main.c` | calls `swapinit`, `tlbinit` and `seginit` |
| `kernel/trap.c` | page faults (`scause` 12, 13, 15) go to `userfault` |
| `kernel/vm.c` | `walk` exported, `uvmunmap`, `userpage` allocates lazy pages; fork and exit know about pages in swap; pages of the segment memory are not given back to `kalloc` |
| `kernel/syscall.c`, `kernel/sched.c` | three new calls; the memory keys go to `vmctl` |
| `user/umalloc.c` | **new**: `malloc` and `free` (next fit, coalescing) |
| `user/falloc.c` | **new**: a free list in real memory with the options and the output of `malloc.py` (§8.2) |
| `user/mem.c`, `heap.c`, `fault.c`, `stack.c`, `refs.c`, `wset.c`, `tlb.c`, `seginfo.c`, `hold.c` | **new**: the demo programs (`hold ... show` prints the map of the segment memory) |
| `user/sh.c` | `vm` (with `fit=`), `vmmap`, `vtop`, `vmstat`, `segs`, `xlate`, `compact` commands |
| `user/repltest.c`, `cowtest.c`, `buddytest.c`, `buddy.c`, `buddy.h` | **new**: the checkers of the labs and the skeleton of the buddy allocator ([lab-replace](lab-replace.md), [lab-cow](lab-cow.md), [lab-buddy](lab-buddy.md)); `struct repl_policy` has a `byref` field, for the lab on policies |
| `tools/paging.py` | **new**: rebuilds the output of `paging-policy.py` from the `REF` events; `run.sh` calls it |
| `demos/address-space.txt`, `segmentation.txt`, `freespace.txt`, `paging.txt`, `tlb.txt`, `swap.txt`, `thrashing.txt` | **new**: the demos of lectures 4, 5, 6, 7, 8 and 9 |

## Appendix B. New system calls, keys and events

| Call | Number | What it does |
|---|---|---|
| `sbrk(n)` | 20 | moves the end of the heap; returns the old end, -1 on error |
| `vmmap(pid)` | 21 | prints regions, present pages and page table size (0 = itself) |
| `vtop(pid, va)` | 22 | prints the translation of `va` level by level |

Numbers 15 to 19 stay free for the labs.

| `sysctl` key | Command | Effect |
|---|---|---|
| `SC_LAZY` (14) | `vm lazy=0\|1` | heap allocated by `sbrk` or at the first access |
| `SC_VMSHOW` (15) | `vm` | prints the configuration |
| `SC_FRAMES` (16) | `vm frames=N` | frames for the heap pages (0 = swap off, at most 256); resets the counters |
| `SC_REPLACE` (17) | `vm replace=P` | replacement policy: `RP_FIFO` 0, `RP_LRU` 1, `RP_OPT` 2, `RP_CLOCK` 3, `RP_RANDOM` 4; resets the counters |
| `SC_DISK` (18) | `vm disk=T` | ticks for each page-in or page-out |
| `SC_VMSTAT` (19) | `vmstat [PID]` | prints references, hits and misses (all processes, or one); with b = 1 prints nothing and returns the misses of process a (0 = the caller), for `repltest` |
| `SC_FUTURE` (20) | (used by `refs`) | the list of the caller's future references, for OPT |
| `SC_VMSEED` (21) | `vm seed=N` | seed of the `random` policy |
| `SC_TLB` (22) | `vm tlb=N` | entries of the TLB model (0 = off, at most 64); empties it and resets the counters |
| `SC_TLBREPL` (23) | `vm tlbreplace=P` | TLB replacement: `TP_LRU` 0, `TP_FIFO` 1, `TP_RANDOM` 2 |
| `SC_ASID` (24) | `vm asid=0\|1` | entries tagged with the ASID (1) or flush at every context switch (0) |
| `SC_TLBSTAT` (25) | (used by `tlb`) | returns the caller's TLB misses; -1 if the model is off |
| `SC_SEGMODE` (26) | `vm seg=off\|bb\|on asize=KB` | how the next programs are placed: `SEG_OFF` 0 (paging), `SEG_BB` 1, `SEG_ON` 2 |
| `SC_SEGSHOW` (27) | `segs [PID]` | segment table of a process; with 0, the map of the segment memory |
| `SC_XLATE` (28) | `xlate PID ADDR` | translation with base and bounds or with the segment table |
| `SC_COMPACT` (29) | `compact` | compacts the segment memory; returns the pages moved |
| `SC_SEGFIT` (30) | `vm fit=first\|best\|worst\|next` | policy of the segment memory: `FIT_FIRST` 0, `FIT_BEST` 1, `FIT_WORST` 2, `FIT_NEXT` 3 |
| `SC_FREEPAGES` (31) | (used by `cowtest`) | returns the free physical pages of `kalloc` |

| Event | When |
|---|---|
| `SBRK pid= old= new=` | every `sbrk` |
| `FAULT pid= va= region= type=` | every page fault; `type` is `lazy` (resolved), `segv`, `prot`, `stack` or `nomem`; `from=kernel` if it comes from `copyin`/`copyout`. With swap on, the heap faults that succeed give `REF` instead |
| `REF pid= page= hit\|miss victim= mem=` | every reference to a heap page managed by swap (§5.4) |
| `EVICT pid= page= slot=` | every page-out |
| `VMPOLICY replace= frames= disk=` | at `trace on` and at every change of the swap configuration |
| `BLOCK pid= why=swap` | the process waits for the disk (`disk` > 0) |
| `TLB pid= page= hit\|miss victim=` | every lookup of the TLB model (§6) |
| `TLBFLUSH pid=` | the model's TLB is flushed at a context switch |
| `TLBPOLICY size= replace= asid=` | at `vm tlb=` |
| `SEGMOVE pid= seg= from= to= pages=` | a segment moves to another block (§7.4) |
| `SEGFAIL ... pages= free= largest=` | no hole is big enough for a segment |
| `COMPACT pages=` | after a compaction |
