*English | [Italiano](internals-block2.it.md)*

# GlassOS, block 2: internals handout

> All commands are run from the `block2` folder of the repository.

Block 2 takes GlassOS from virtualizing the CPU to virtualizing **memory**
(OSTEP, chapters 13-23). Block 2 contains all of block 1: processes, traps,
the scheduler and the demos work as before, and the
[block 1 handout](../../block1/docs/internals-block1.md) remains the reference
for those parts. This handout describes only what is new.

**Status:** lectures 4 (address space and memory API) and 7 (paging and
multi-level tables) are ready. Base & bounds and segmentation (lecture 5),
free-space management (6), the TLB (8) and swapping (9) will follow.

## Contents

0. [What changes from block 1](#0-what-changes-from-block-1)
1. [The address space: regions](#1-the-address-space-regions-ch-13) (ch. 13)
2. [The memory API: `sbrk` and `malloc`](#2-the-memory-api-sbrk-and-malloc-ch-14) (ch. 14)
3. [Page faults](#3-page-faults-ch-14-and-21) (ch. 14 and 21)
4. [Paging from the inside: `vtop`](#4-paging-from-the-inside-vtop-ch-18-and-20) (ch. 18 and 20)
5. [Review questions](#5-review-questions)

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

Block 2's boot output has one more line:

```
[boot] vm       ch. 13-16 regions: code rodata data heap guard stack; heap allocated by sbrk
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
pid 2 (sh): page table 0x87fe8000, heap eager
REGION  START       END         PERM  PAGES  PRESENT
code    0x40001000  0x4000227a  r-x   2      2
rodata  0x40003000  0x40003860  r--   1      1
data    0x40004000  0x40004098  rw-   1      1
heap    0x40005000  0x40005000  rw-   0      0
guard   0x7fffb000  0x7fffc000  ---   1      0
stack   0x7fffc000  0x80000000  rw-   4      4
present pages: 8 (32 KB); page faults resolved: 0
page table: 4 pages (16 KB) = 1 root + 1 level-1 + 2 level-0
a linear table for the same 1 GB would take 262144 entries x 8 bytes = 2048 KB
```

- `PAGES` is how many pages the region covers; `PRESENT` how many are really
  in the page table. For now they match, except for the guard and a lazy heap (§3).
- `END` is exact to the byte: the shell's code ends at `0x4000227a`, in the
  middle of its second page.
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
- `malloc` picks the first block that is big enough (**first fit**) and
  splits it, handing the program the *tail* of the block;
- `free` puts the block back in the list and joins it with free neighbors
  (**coalescing**);
- if no block is big enough, `morecore` asks the kernel for at least 4 KB with `sbrk`.

Lecture 6 will turn this part into a plugin with first, best and worst fit,
like the `malloc.py` simulator.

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
  level 2: table 0x87fe8000 [  1] = 0x0000000021ff9c01 V-------  -> table 0x87fe7000
  level 1: table 0x87fe7000 [511] = 0x0000000021ff8401 V-------  -> table 0x87fe1000
  level 0: table 0x87fe1000 [511] = 0x0000000021ff80d7 VRW-U-AD  -> page 0x87fe0000
  physical address 0x87fe0ff0
```

- Each line is a memory access the hardware makes to translate: three
  accesses for every address, which is why the TLB is needed (lecture 8).
- The bits are `V R W X U G A D`. A PTE with only `V` points to the next
  level's table; one with `R`, `W` or `X` is a **leaf** and points to the page.
- The PTE holds the physical page number shifted by 10 bits:
  `0x21ff80d7 >> 10 << 12 = 0x87fe0000`.

Other useful cases:

| Address | What you see |
|---|---|
| `0x40001000` | the code: leaf `VR-XU-AD` |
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

## 5. Review questions

1. What is the difference between a region and a page present in the page table? How can there be one without the other?
2. Why, after a resolved page fault, does the program repeat the same instruction, while after a system call it continues from the next one?
3. `fault kernel` reads an address that is mapped in the process's page table. Why is there a page fault anyway?
4. What would happen to the stack without the guard page?
5. With lazy allocation, a program passes `read()` a heap buffer it has never touched. Who allocates the page, and how?
6. Why does `mem & mem` print the same address in both processes?
7. How many memory accesses does it take to translate an address in Sv39? And a kernel address?
8. With `heap 65536 65536` the page table takes 36 pages. Where does the number 36 come from?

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

</details>

## Appendix A. New and changed files

| File | What changes |
|---|---|
| `kernel/vmspace.c` | **new**: regions, page faults, `sbrk`, `vmmap`, `vtop`, the `lazy` key |
| `kernel/proc.h` | `struct region`, `rg[NREGION]` and `nfaults` in `struct proc` |
| `kernel/exec.c` | builds the regions from the ELF segments |
| `kernel/proc.c` | `kfork` copies the regions |
| `kernel/trap.c` | page faults (`scause` 12, 13, 15) go to `userfault` |
| `kernel/vm.c` | `walk` exported, `uvmunmap`, `userpage` allocates lazy pages |
| `kernel/syscall.c`, `kernel/sched.c` | three new calls; the memory keys go to `vmctl` |
| `user/umalloc.c` | **new**: `malloc` and `free` |
| `user/mem.c`, `heap.c`, `fault.c`, `stack.c` | **new**: the demo programs |
| `user/sh.c` | `vm`, `vmmap`, `vtop` commands |
| `demos/address-space.txt`, `paging.txt` | **new**: the demos of lectures 4 and 7 |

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

| Event | When |
|---|---|
| `SBRK pid= old= new=` | every `sbrk` |
| `FAULT pid= va= region= type=` | every page fault; `type` is `lazy` (resolved), `segv`, `prot`, `stack` or `nomem`; `from=kernel` if it comes from `copyin`/`copyout` |
