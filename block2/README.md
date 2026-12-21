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
| 5 | Base & bounds, segmentation | ch. 15-16 | planned |
| 6 | Free-space management | ch. 17 | planned |
| 7 | Paging, multi-level tables | ch. 18, 20 | done |
| 8 | TLB | ch. 19 | planned |
| 9 | Swapping: mechanisms and policies | ch. 21-22 | lazy allocation done; swap planned |

- [Usage](#usage)
- [What is new](#what-is-new)
- [Internals handout](docs/internals-block2.md): regions, `sbrk` and `malloc`, page faults, `vtop` and page table sizes; with review questions and answers

## Usage

```bash
make qemu
make demo D=demos/address-space.txt
```

### Demos

| Demo | Lecture | What it shows |
|---|---|---|
| `address-space.txt` | 4 | the regions of a process, `mem & mem` (same address, different integers), invalid accesses explained, stack overflow, eager and lazy heap |
| `paging.txt` | 7 | `vtop` on code, stack, an unmapped address and the kernel; page table size as the heap grows, compared with a linear table |

All the [block 1 demos](../block1/README.md#demos) work here too, with the same results.

### New shell commands

| Command | Effect |
|---|---|
| `vm` | show the memory settings |
| `vm lazy=0\|1` | heap pages allocated by `sbrk` (0, default) or at the first access (1) |
| `vmmap [PID]` | regions, present pages and page table size of a process (default: the shell) |
| `vtop PID ADDR` | translate a virtual address level by level (`ADDR` in hex, `0x...`) |

The [block 1 commands](../block1/README.md#shell-commands) (`sched`, `trace`, `ps`, ...) are unchanged.

### New programs

| Program | What it does |
|---|---|
| `mem [N]` | `mem.c` from chapters 2 and 13: an integer on the heap, its address, incremented N times |
| `heap KB [TOUCH]` | grows the heap by KB kilobytes, touches TOUCH of them, prints its map |
| `fault null\|code\|kernel\|heap` | an invalid access on purpose (`null.c` from chapter 14 and more) |
| `stack` | recursion until the stack runs into the guard page |

## What is new

- **Regions** (`kernel/vmspace.c`, `struct region` in `kernel/proc.h`): each
  process knows its code, rodata, data, heap, guard page and stack.
- **`sbrk`** and a user **`malloc`/`free`** (`user/umalloc.c`, K&R free list).
- **Page faults handled**: lazy allocation of the heap, and a clear message
  for segmentation faults, protection faults and stack overflows.
- **`vmmap`** and **`vtop`**: the address space and the page table, visible
  from the shell.
- **Trace events** `SBRK` and `FAULT`.

The full list of changed files is in the
[handout, appendix A](docs/internals-block2.md#appendix-a-new-and-changed-files).
The [system call lab](../block1/docs/lab-syscall.md) of block 1 works here too:
numbers 15-19 are left free for it.
