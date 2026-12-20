*English | [Italiano](internals-block1.it.md)*

# GlassOS, block 1: internals handout

This handout describes how block 1 of GlassOS works inside:
- how the kernel image is built;
- how boot happens, step by step;
- how memory is initialized and how a process's address space is created;
- how limited direct execution is implemented: traps, system calls, timer;
- which system calls and interrupts there are, and how the UART works;
- which are the main files and data structures;
- how the fundamental paths work: system call, timer, context switch, `fork`/`exec`/`wait`.

References: OSTEP chapters 4-9 (processes, process API, limited direct
execution, scheduling, MLFQ, lottery) and 18-20 (paging), lessons 1-3 of the course.
For using the system and the demos, see the [README](../README.md).

---

## 1. The big picture

GlassOS runs on a 64-bit RISC-V machine emulated by QEMU. There are four
layers, each with its own privilege:

```
┌──────────────────────────────────────────────┐
│ U-mode   user programs: init, sh, job ...    │  user/
├──────────────────────────────────────────────┤
│ S-mode   GlassOS kernel                      │  kernel/
├──────────────────────────────────────────────┤
│ M-mode   OpenSBI (firmware)                  │  provided by QEMU (-bios default)
├──────────────────────────────────────────────┤
│ QEMU     "virt" machine: CPU, 128 MB, UART   │
└──────────────────────────────────────────────┘
```

- **U-mode** (User): programs cannot touch the hardware or the kernel's memory.
- **S-mode** (Supervisor): the kernel manages processes, memory and traps.
- **M-mode** (Machine): OpenSBI, the firmware. It starts the machine and offers the
  kernel a few services through the `ecall` instruction: programming the timer and powering off.

The kernel is **monolithic** (everything in a single program) and runs on **a single
CPU**. It runs with interrupts off, except in the scheduler's idle loop:
this is why block 1 needs no locks.

### The folders

```
glassos/
├── kernel/     the kernel (about 2050 lines of C and assembly)
├── user/       user programs and a small C library
├── include/    syscall.h: system call numbers, shared
├── lib/        format.c: the printf used by both the kernel and the programs
├── tools/      gantt.py (trace → Gantt) and run.sh (runs the demos)
├── demos/      demo scripts
└── Makefile
```

---

## 2. How the image is built

`make` produces a single file, `build/kernel.elf`, which contains **both the kernel and
the user programs**. There is no file system (it comes in block 5), so the
programs are embedded in the kernel:

```
 user/init.c ─┐
 user/sh.c   ─┤  gcc + user/user.ld        build/user/init, sh, job ...
 user/job.c  ─┼─────────────────────────►  (ELF files, address 0x40001000)
 ...         ─┘  + start.S, usys.S, ulib.c          │
                                                    │ Makefile generates
                                                    ▼
                                           build/userprogs.S
                                           (.incbin of each program
                                            + the progtab table)
                                                    │
 kernel/*.c, kernel/*.S ─┐                          │
 lib/format.c           ─┼── gcc + kernel/kernel.ld ┴──►  build/kernel.elf
                         │   (address 0x80200000)         build/kernel.asm
```

- `kernel/kernel.ld` (linker script) places the kernel at `0x80200000`, the address
  OpenSBI jumps to. It also defines the symbols `__bss_start`, `__bss_end` and `end`,
  the last one being the end of the kernel, where free memory starts.
- `user/user.ld` places each program at `0x40001000`, in user space, with three
  separate segments: code (R X), constants (R), data (R W).
- `exec()` looks up programs by name in the `progtab` table.
- `build/kernel.asm` is the kernel disassembly with the C source next to it: useful with gdb.

---

## 3. Boot, step by step

```
 QEMU powers on the CPU
   │  (pc = 0x1000, QEMU reset ROM)
   ▼
 ┌─ M-mode ── OpenSBI (0x80000000) ─────────────────────────────────────────┐
 │  initializes the machine and the UART, protects its own memory,          │
 │  prints "OpenSBI ... Domain0 ... Boot HART ...", delegates traps to S    │
 │  jumps to 0x80200000 in S-mode with a0 = CPU id, a1 = device tree        │
 └──────────────────────────────────────────────────────────────────────────┘
   ▼
 ┌─ S-mode ── kernel/entry.S: _entry ───────────────────────────────────────┐
 │  1. clears .bss (uninitialized global variables)                         │
 │  2. sp = stack0_top (a 16 KB stack for boot)                             │
 │  3. call main                                                            │
 └──────────────────────────────────────────────────────────────────────────┘
   ▼
 ┌─ kernel/main.c: main(hartid, dtb) ───────────────────────────────────────┐
 │  kprintf    "GlassOS - a glass-box operating system for OSTEP"           │
 │  sbiinit()     sbi.c     OpenSBI version, hart, device tree              │
 │  imageinfo()   main.c    sections of the kernel image                    │
 │  uartinit()    uart.c    the UART is already set up by OpenSBI           │
 │  kinit()       kalloc.c  all free RAM into a free list of pages          │
 │  kvminit()     vm.c      kernel page table; turns on Sv39                │
 │  procinit()    proc.c    process table: all UNUSED                       │
 │  sched_init()  sched.c   initial policy: round robin, quantum 1          │
 │  trapinit()    trap.c    stvec = kernelvec (where to jump on traps)      │
 │  timerinit()   trap.c    first timer interrupt in 10 ms; enables it      │
 │  progsinit()   exec.c    lists the programs embedded in the kernel       │
 │  userinit()    proc.c    creates process 1 and runs kexec("init")        │
 │  scheduler()   proc.c    infinite loop: never returns                    │
 └──────────────────────────────────────────────────────────────────────────┘
   ▼
 ┌─ first context switch ───────────────────────────────────────────────────┐
 │  scheduler() picks init → swtch() → forkret() → usertrapret()            │
 │  → userret: reloads the registers, sret                                  │
 │  the CPU switches to U-mode at address 0x40001000                        │
 └──────────────────────────────────────────────────────────────────────────┘
   ▼
 ┌─ U-mode ─────────────────────────────────────────────────────────────────┐
 │  init: _start (user/start.S) → main() → fork() → the child exec("sh")    │
 │  sh:   "GlassOS shell: type 'help' ..."  →  prompt  glass$               │
 └──────────────────────────────────────────────────────────────────────────┘
```

The first process is not born with `fork`: `userinit()` builds it by hand.
On its first turn it starts from `forkret()`, the same place as every newly
created child, which "returns" it to user mode as if it had just come back from a trap.

### What you see at boot

Each initialization function prints a `[boot]` line with the component's
name, the OSTEP chapter it implements and the real values of this machine.
This is the output after OpenSBI's lines (the OpenSBI version and the
addresses depend on QEMU and on the build):

```
GlassOS - a glass-box operating system for OSTEP
[boot] sbi      ch. 6     OpenSBI v1.3 in M-mode, SBI spec 1.0, hart 0, device tree 0x87e00000
[boot] kernel   -         image 0x80200000-0x80277000, 476 KB: text 14, rodata 161, data 1, bss 292 KB
[boot] kernel   ch. 6     S-mode, .bss cleared, boot stack stack0 (16 KB)
[boot] uart     ch. 36    16550 at 0x10000000, polled, set up by OpenSBI
[boot] kalloc   ch. 17    free list 0x80277000-0x88000000: 32137 pages of 4 KB (125 MB)
[boot] vm       ch. 18-20 kernel page table 0x87fff000: devices 0-1 GB, RAM 2-3 GB (identity)
[boot] vm       ch. 18-20 Sv39 on, satp 0x8000000000087fff; user space 0x40000000-0x80000000
[boot] proc     ch. 4     32 slots at 0x8026e160, kernel stacks 32 x 8 KB at 0x8022e160
[boot] sched    ch. 7-9   policy rr q=1; plugins: fifo sjf stcf rr mlfq lottery
[boot] trap     ch. 6     stvec = kernelvec 0x80203260; uservec 0x802032c0, userret 0x80203342
[boot] trap     ch. 6     14 system calls: number in a7, arguments in a0-a5
[boot] timer    ch. 6     100 Hz, 1 tick = 10 ms = 100000 cycles at 10 MHz, via SBI
[boot] exec     ch. 5     6 programs in .rodata: init sh job iojob cpu forkdemo
[boot] proc     ch. 4-5   pid 1 init: page table 0x87ffd000, 10 pages, entry 0x40001000, sp 0x7fffffe0
[boot] sched    ch. 6-7   scheduler loop: interrupts on only when idle
```

| Line | Function | What it says |
|---|---|---|
| `sbi` | `sbiinit` (`sbi.c`) | asks OpenSBI, through its "base" extension, for its version and implementation. `hart` and `device tree` are the values of `a0` and `a1` passed by OpenSBI to `_entry`, which reach `main` untouched |
| `kernel` | `imageinfo` (`main.c`) | section sizes, from the symbols defined in `kernel.ld`. `rodata` is large because it holds the user programs |
| `uart` | `uartinit` (`uart.c`) | the serial port needs no programming: the firmware already did it |
| `kalloc` | `kinit` (`kalloc.c`) | the free list's range and the number of pages (§4.3) |
| `vm` | `kvminit` (`vm.c`) | where the kernel table is (the first page `kalloc` hands out, the highest in RAM) and the value of `satp` (§4.4): the `8` at the top is Sv39 mode, the rest is the table's page number |
| `proc` | `procinit` (`proc.c`) | the process table and the kernel stacks, both in `.bss` |
| `sched` | `sched_init` (`sched.c`) | the initial policy and the available plugins |
| `trap` | `trapinit` (`trap.c`) | the addresses of the three trap entry and exit points (§5) |
| `timer` | `timerinit` (`trap.c`) | the tick frequency (§5.5) |
| `exec` | `progsinit` (`exec.c`) | the programs `exec` can load |
| `proc` | `userinit` (`proc.c`) | the first process and the 10 pages it uses (§4.5) |
| `sched` | `main` | from here on the kernel lives in the scheduler loop |

The full mapping between chapters and components is in the table in the
[README](../README.md#ostep-chapters-and-glassos-components).

Memory after boot, and how it gets there, is described in detail in §4.

---

## 4. Memory: initialization and address spaces

References: OSTEP ch. 13 (address spaces), 17 (free list), 18-20 (paging).
Files involved:

| File | What it does for memory |
|---|---|
| `kernel/kernel.ld` | decides where the kernel's code, data and `.bss` go; defines `end` |
| `kernel/entry.S` | clears `.bss`, sets up the boot stack `stack0` |
| `kernel/param.h` | `PHYSTOP` (end of RAM), `USER_BASE`, `USER_TOP`, `USTACK_PAGES` |
| `kernel/riscv.h` | PTE bits (`PTE_V`, `PTE_R` ...), macros `PX`, `PA2PTE`, `MAKE_SATP` |
| `kernel/kalloc.c` | physical page allocator: `kinit`, `kalloc`, `kfree` |
| `kernel/vm.c` | Sv39 page tables: `kvminit`, `walk`, `uvmcreate`, `uvmmap`, `uvmcopy`, `uvmfree`, `copyin`, `copyout` |
| `kernel/exec.c` | builds a program's address space: ELF segments, stack, `argv` |
| `kernel/proc.c` | each process's kernel stack (`kstacks`), `allocproc`, `freeproc` |

### 4.1 Physical RAM, and who uses it

QEMU with `-m 128M` puts RAM from `0x80000000` to `0x88000000` (`PHYSTOP`).
It loads `kernel.elf` at the addresses written in the ELF file, that is, the
ones chosen by `kernel/kernel.ld`. The values below are from the current build
(you can read them in the `[boot] kernel` line or with `nm build/kernel.elf`):

| Addresses | Contents | Size |
|---|---|---|
| `0x80000000`-`0x8005ffff` | OpenSBI: firmware code and data, protected (see below) | 384 KB |
| `0x80200000` | `.text`: kernel code, `_entry` first | 14 KB |
| `0x80204000` | `.rodata`: kernel constants **and the user programs' ELF files** (`build/userprogs.S`), with the `progtab` table | 160 KB |
| `0x8022d000` | `.data`: initialized global variables | < 1 KB |
| `0x8022e000` | `.bss`: `kstacks` (32 stacks of 8 KB = 256 KB), `procs[32]`, `stack0` (16 KB) | 292 KB |
| `0x80277000` = `end` | **start of free memory**, up to `PHYSTOP` | 32137 pages (125.5 MB) |

At boot OpenSBI prints the regions it protects with PMP (Physical Memory
Protection), for example:

```
Domain0 Region01 : 0x0000000080040000-0x000000008005ffff M: (R,W) S/U: ()
Domain0 Region02 : 0x0000000080000000-0x000000008003ffff M: (R,X) S/U: ()
Domain0 Next Address : 0x0000000080200000
```

`S/U: ()` means those pages can be neither read nor written from S and U
mode: even the kernel is a "guest" of the firmware.

The full picture, physical and virtual:

```
 Physical RAM                        Each process's (virtual) space
 0x88000000 ┌───────────────────┐    0x80000000 ┌───────────────────┐
            │ free pages        │               │ stack (4 pages)   │
            │ (kalloc's free    │    0x7fffc000 ├───────────────────┤
            │ list, ~125 MB)    │               │ (not mapped)      │
        end ├───────────────────┤               ├───────────────────┤
            │ kernel, ELF       │               │ data, constants,  │
            │ programs, kernel  │               │ code              │
            │ stacks            │    0x40001000 ├───────────────────┤
 0x80200000 ├───────────────────┤               │ (empty page)      │
            │ OpenSBI           │    0x40000000 └───────────────────┘
 0x80000000 └───────────────────┘
                                                + the kernel (RAM and devices),
                                                  mapped without the U bit
```

### 4.2 Step 1: `.bss` and the boot stack (`entry.S`)

When OpenSBI jumps to `_entry`, paging is off: every address is a physical
address. Before running any C, two things are needed:

1. **clear `.bss`**, from `__bss_start` to `__bss_end`. C assumes that global
   variables without an initializer are 0: `kalloc`'s `freelist`, the
   `UNUSED` state (= 0) of every `procs[]` entry, `ticks`...
   Nobody has done it for us.
2. **a stack**: `sp = stack0_top`, 16 KB reserved in `.bss` itself.
   `main` uses it, and then the scheduler loop for the whole life of the system.

The processes' kernel stacks are **not allocated**: they are a static array
`kstacks[NPROC][8192]` in `proc.c`, and `allocproc()` gives process `i`
the stack `kstacks[i]`.

### 4.3 Step 2: the free list of physical pages (`kalloc.c`)

```c
struct run { struct run *next; };   // lives INSIDE the free page
static struct run *freelist;

void kinit(void) {
  for (p = PGROUNDUP(end); p + PGSIZE <= PHYSTOP; p += PGSIZE)
    kfree((void *)p);               // 32137 times
}
```

- No extra memory is needed to know which pages are free: the first 8 bytes
  of each free page hold the pointer to the next one (OSTEP ch. 17,
  "embedding a free list").
- `kfree` pushes onto the head, `kalloc` pops from the head: it is a stack (LIFO).
  Since `kinit` frees pages in increasing order, the first page `kalloc`
  hands out is the last one in RAM, `0x87fff000`, and then it goes down.
- `kalloc` **zeroes** every page it hands out. This serves three purposes: a new
  page table has all entries invalid; a program's `.bss` starts at zero
  without any extra code; a process cannot read data left behind by a
  terminated process.
- `kfree` checks that the address is aligned and inside `[end, PHYSTOP)`:
  a bug here becomes an immediate `panic` instead of silent corruption.

Note: OpenSBI passes the kernel the device tree in `a1` (`Next Arg1` =
`0x87e00000`, at the top of RAM). GlassOS does not read it, because it knows
the machine's addresses from `param.h`, so it treats that area as free too
and sooner or later overwrites it.

### 4.4 Step 3: the kernel page table and Sv39 (`vm.c`)

**How Sv39 translates.** A virtual address uses 39 bits: three 9-bit indexes
and a 12-bit offset. Each table is a 4 KB page with 512 entries (PTEs) of
8 bytes.

```
 VA 0x40001000 = │ VPN[2]=1 │ VPN[1]=0 │ VPN[0]=1 │ offset 0x000 │
                    9 bits     9 bits     9 bits     12 bits

 satp ─► root ──[1]──► L1 table ──[0]──► L0 table ──[1]──► physical page
         [0] devices  (leaf: 1 GB gigapage)
         [2] RAM      (leaf: 1 GB gigapage)
```

A PTE holds the physical page number (`PA2PTE(pa)` = `pa >> 12 << 10`)
and 10 flag bits:

| Bit | Name | Meaning |
|---|---|---|
| 0 | `V` | valid entry |
| 1, 2, 3 | `R`, `W`, `X` | read, write, execute. **If all three are 0 the entry points to the next-level table**; if at least one is 1 it is a leaf |
| 4 | `U` | accessible from user mode |
| 6, 7 | `A`, `D` | accessed, dirty: GlassOS sets them to 1 right away, so the hardware does not have to update them |

`PX(level, va)` extracts the index for the given level. A leaf in the root
table maps 1 GB in one go (a gigapage).

**`kvminit()`** builds a table with only two entries:

```c
kernel_pt = kalloc();                        // the page 0x87fff000
kernel_pt[0] = PA2PTE(0)          | V R W   | A D;   // 0-1 GB: UART and other devices
kernel_pt[2] = PA2PTE(0x80000000) | V R W X | A D;   // 2-3 GB: all of RAM
kvmuse(kernel_pt);   // csrw satp, (8 << 60) | (kernel_pt >> 12) ; sfence.vma
```

- RAM is mapped with an **identity mapping**: virtual address = physical
  address. That is why the instruction after `csrw satp` keeps working:
  the `pc` was a physical address and is also a valid virtual address.
  For the same reason the kernel can use the physical pointers returned by
  `kalloc` as they are.
- Neither entry has the `U` bit: user code cannot reach them.
- `8 << 60` in `satp` selects Sv39 mode; `sfence.vma` flushes the TLB.
- After `kvminit` the kernel always runs with paging on.

### 4.5 Step 4: a process's address space

Each process has its own root table, created by `uvmcreate()`:

```c
pt = kalloc();
pt[0] = kernel_pt[0];   // same devices
pt[2] = kernel_pt[2];   // same RAM
// pt[1], the gigabyte 0x40000000-0x7fffffff, is the process's memory
```

Entries 0 and 2 are shared: when a trap arrives the kernel is already mapped
and there is no need to change `satp`. The scheduler loads the process's table
with `kvmuse(p->pagetable)` before `swtch` and goes back to `kernel_pt` afterwards.

**`kexec()`** fills entry 1 from the ELF file:

1. for each `PT_LOAD` segment of the file, for each page: `uvmmap(pt, va, perm)`,
   which calls `walk(pt, va, 1)` to create the missing intermediate tables,
   takes a page with `kalloc` and writes the leaf PTE. The permissions come
   from the segment flags: code `R X U`, constants `R U`, data `R W U`;
2. copies the file's bytes with `copyout_raw` (code is not writable, so it
   needs a copy that ignores `W`). The part past `filesz`, the program's
   `.bss`, stays zero because `kalloc` zeroes pages;
3. maps 4 stack pages below `USER_TOP` (`0x7fffc000`-`0x7fffffff`, `R W U`);
4. copies the arguments to the top of the stack. For `job 30`:

```
 0x80000000  USER_TOP
 0x7ffffff0  "job\0"
 0x7fffffe0  "30\0"
 0x7fffffc0  argv[] = { 0x7ffffff0, 0x7fffffe0, 0 }   ◄── sp, a1
                                                          a0 = argc = 2
```

5. only at the end, when nothing can fail any more, replaces the old table
   and frees it with `uvmfree`. If something goes wrong before that, the
   process keeps its memory and `exec` returns -1.

This is what `init`'s table looks like after `kexec`:

```
 root (1 page)
 ├── [0] devices gigapage             (kernel's, no U)
 ├── [2] RAM gigapage                 (kernel's, no U)
 └── [1] L1 table (1 page)
      ├── [0]   L0 table (1 page)           covers 0x40000000-0x401fffff
      │          ├── [1] code       0x40001000   R X U
      │          └── [2] constants  0x40002000   R U
      └── [511] L0 table (1 page)           covers 0x7fe00000-0x7fffffff
                 └── [508..511] stack  0x7fffc000-0x7fffffff   R W U
```

10 pages in total: 4 for tables, 2 for the program, 4 for the stack. You can
check it: at boot the `[boot] kalloc` line shows 32137 pages, and the `ps`
command right after shows `free physical pages: 32115`. The difference, 22
pages, is `kernel_pt` (1) + `init` (10) + `sh` (11: it also has a data page).

### 4.6 `fork` and freeing memory

- `uvmcopy()` (in `kfork`) duplicates the **whole** tree under entry 1: for every
  table and every page it allocates a new one, copies the 4 KB and keeps the
  same flags. So parent and child have different physical pages at the same
  virtual addresses. This is the "eager" copy: copy-on-write is a future exercise.
- `uvmfree()` walks the tree under entry 1 with `freetree` and gives every
  page back to `kfree`, tables included. Entries 0 and 2 are left alone: they
  belong to the kernel. It is called in `exec` (old table) and in `wait`
  (`freeproc`, when the parent reaps the zombie).

### 4.7 How the kernel reads user memory: `copyin` and `copyout`

`write(1, buf, n)` passes the kernel a **user virtual address**.
The kernel never uses it as a pointer:

```c
static uint64 userpage(pagetable_t pt, uint64 va, int need) {
  if (va < USER_BASE || va >= USER_TOP) return 0;   // only the user gigabyte
  pte = walk(pt, va, 0);
  if (!pte || !(*pte & PTE_V) || (*pte & need) != need) return 0;
  return PTE2PA(*pte);                              // physical address
}
```

`copyin` asks for `U|R`, `copyout` for `U|W`, and then they copy through the
**physical address**, which the kernel can see thanks to the identity mapping of RAM.
There are two reasons:

- **security:** if the kernel dereferenced `buf` as it is, a program could
  pass a kernel address (which is mapped!) and have the kernel read or write
  protected memory for it. `userpage` accepts only user addresses with the
  right permissions;
- **hardware:** with the `SUM` bit of `sstatus` at 0 (GlassOS never sets it),
  S-mode cannot access pages with the `U` bit. A direct access would cause a
  page fault in the kernel.

---

## 5. Limited direct execution in detail

Reference: OSTEP ch. 6. The idea: the program runs **directly** on the CPU,
at full speed, but with **limits**. There are two problems to solve:

1. **Restricted operations:** the program must not be able to do I/O, change
   the page table or power off the machine. It runs in U-mode and, when it
   needs the kernel, it makes a trap.
2. **Getting the CPU back:** the kernel is not running while the program is.
   How does it regain control if the program does not give it back? With the
   timer interrupt.

### 5.1 From OSTEP concepts to RISC-V and GlassOS

| OSTEP concept | In RISC-V | In GlassOS |
|---|---|---|
| user mode / kernel mode | U-mode / S-mode; the previous mode is in `sstatus.SPP` | |
| trap table, set at boot | the `stvec` register: the address to jump to for **every** trap | `trapinit()` (`kernelvec`), `usertrapret()` (`uservec`) |
| trap instruction | `ecall` | `user/usys.S` |
| return-from-trap | `sret` | end of `userret` in `kernelvec.S` |
| system call number | register `a7`; arguments in `a0`-`a5`; result in `a0` | `syscall()` in `syscall.c` |
| per-process kernel stack | | `kstacks[i]`, address in `trapframe.kernel_sp` |
| saving registers on a trap | the hardware saves **only** `pc`, cause and mode | `uservec` saves all 31 registers in the `trapframe` |
| timer interrupt | `sie.STIE`, requested from OpenSBI | `timerinit()`, `clockintr()`, `sbi_set_timer()` |
| context switch | | `swtch.S`, called by `sched()` and `scheduler()` |

### 5.2 The control registers (CSRs) involved

| CSR | Who writes it | Contents |
|---|---|---|
| `stvec` | kernel | address of the trap handler: `uservec` when returning to U-mode, `kernelvec` while in the kernel |
| `sepc` | hardware on a trap, kernel before `sret` | the `pc` where the trap happened / where `sret` will return |
| `scause` | hardware | the reason: 8 = `ecall` from U-mode, timer = interrupt (top bit set) + 5, 13/15 = page fault ... |
| `stval` | hardware | extra information, for example the address that caused a page fault |
| `sstatus` | both | `SIE`: interrupts enabled in S-mode; `SPIE`: value of `SIE` before the trap; `SPP`: mode before the trap (0 = U) |
| `sscratch` | kernel | in U-mode it holds the address of the process's `trapframe` |
| `sie` | kernel | which interrupts are enabled; GlassOS turns on only `STIE` (timer) |
| `satp` | kernel | the page table in use (see §4.4) |

The functions `r_sepc()`, `w_stvec()` ... are in `kernel/riscv.h`: each is a
single `csrr` or `csrw` instruction.

### 5.3 What the hardware does, and what it doesn't

When a trap happens, the CPU does all of this in one step:

```
 sepc  ← pc                  (where to resume)
 scause, stval ← reason
 sstatus.SPP  ← current mode (U = 0)
 sstatus.SPIE ← sstatus.SIE
 sstatus.SIE  ← 0            (interrupts off)
 mode         ← S
 pc           ← stvec
```

And with `sret`, the reverse:

```
 pc           ← sepc
 mode         ← sstatus.SPP
 sstatus.SIE  ← sstatus.SPIE
```

Everything else is done by software. In particular **the CPU saves no
general-purpose registers and does not switch stacks**: on x86, as OSTEP
describes, the hardware does part of this work; on RISC-V `uservec` takes care of it.

### 5.4 A system call's journey, instruction by instruction

**1. The program (U-mode).** `write(1, "hello", 5)` is an ordinary function
call: the compiler puts the arguments in `a0`, `a1`, `a2` and jumps to
`write`, defined in `user/usys.S`:

```asm
write: li a7, SYS_write    # system call number
       ecall               # trap: the CPU switches to S-mode and jumps to stvec
       ret                 # we get here after sret, with the result in a0
```

**2. `uservec` (`kernel/kernelvec.S`), still with the program's registers.**
The problem: to save the registers you need a register holding the address
to save them to, but every register holds a value of the program. The
solution is `sscratch`, prepared in advance with the address of the `trapframe`:

```asm
uservec:
    csrrw a0, sscratch, a0   # swap: a0 = &trapframe, sscratch = user's a0
    sd ra, 0(a0)             # saves ra, sp, gp, ... t6 at the trapframe offsets
    sd sp, 8(a0)
    ...
    csrr t0, sscratch        # gets back the original a0
    sd t0, 72(a0)
    ld sp, 256(a0)           # sp = trapframe.kernel_sp: now on the kernel stack
    call usertrap
```

The offsets (0, 8, ..., 248 = `epc`, 256 = `kernel_sp`) must match the order
of the fields of `struct trapframe` in `proc.h`: the comment there warns not to change it.

**3. `usertrap()` (`kernel/trap.c`), in C on the kernel stack.**

```c
w_stvec((uint64)kernelvec);   // from here on, a trap would go to kernelvec
p->tf.epc = r_sepc();         // where the program was
if (r_scause() == SCAUSE_ECALL_U) {
  p->tf.epc += 4;             // on return, skip the ecall instruction
  syscall();
} ...
usertrapret();
```

- `stvec` changes first: `uservec` assumes that `sscratch` holds the
  trapframe, which is no longer true inside the kernel.
- `sepc` is copied into the trapframe because the process might give up the
  CPU (for example with `sleep`) and another process would overwrite `sepc`.
- `+4`: without it, the program would execute `ecall` again forever.

**4. `syscall()` (`kernel/syscall.c`).** It reads the number from `tf->a7` and the
arguments from `tf->a0`, `tf->a1` ...: these are the values saved by `uservec`. For
`SYS_write` it calls `sys_write`, which copies the buffer with `copyin` (§4.7) and
writes it to the UART. The result goes into `tf->a0`, which `userret` will load into `a0`.

**5. `usertrapret()` (`kernel/trap.c`), the return.**

```c
intr_off();                       // no interrupts while the CSRs are being set up
w_stvec((uint64)uservec);         // the next trap will come from U-mode
w_sscratch((uint64)&p->tf);       // for uservec's next csrrw
x = r_sstatus();
x &= ~SSTATUS_SPP;                // sret will return to U-mode
x |= SSTATUS_SPIE;                // with interrupts enabled
w_sstatus(x);
w_sepc(p->tf.epc);                // where to resume
userret(&p->tf);
```

**6. `userret` (`kernel/kernelvec.S`).** It reloads all registers from the
trapframe, `a0` last because it holds the trapframe's address, and executes
`sret`. The CPU returns to U-mode at the instruction after `ecall`.

Summary:

```
 U  user/usys.S      li a7, SYS_write ; ecall
 ─────────────────── the CPU switches to S-mode and jumps to stvec = uservec ──
 S  kernelvec.S      uservec: saves registers in the trapframe, switches to the kernel stack
    trap.c           usertrap: scause = 8 (ecall from user) → epc += 4
    syscall.c        syscall: reads a7 → sys_write → copyin + uart_putc
    trap.c           usertrapret: stvec = uservec, sscratch = trapframe, sepc = epc
    kernelvec.S      userret: reloads registers ; sret
 ─────────────────── the CPU returns to U-mode, at the instruction after ecall ─
 U  the result is in a0
```

### 5.5 The timer: how the kernel gets the CPU back

**Setup.** `timerinit()` asks OpenSBI for the first interrupt in 10 ms
(`sbi_set_timer(r_time() + TIMEBASE / TICK_HZ)`, that is, 100,000 cycles of
the 10 MHz timer) and turns on `STIE` in `sie`. The kernel cannot program the
timer by itself: the compare register is accessible only in M-mode, so
`sbi_set_timer` does an `ecall` into OpenSBI (the SBI "TIME" extension). When the
moment comes, OpenSBI signals a timer interrupt to S-mode.

**When it can arrive.** Interrupts are enabled (`SIE` = 1) in only two situations:
- while a user program runs: `usertrapret` sets `SPIE` = 1, and `sret` copies it into `SIE`;
- in the scheduler's idle loop (`intr_on()` after `wfi`), when nobody is ready.

In all other kernel code `SIE` is 0: a trap turns it off automatically and
nobody turns it back on. This is why the kernel is never interrupted in the
middle of one of its operations.

**What happens on every tick.** The hardware enters `uservec` just as for a
system call; `usertrap` finds `scause` = timer and does:

```c
clockintr();                       // next interrupt in 10 ms, ticks++, wake sleepers
p->runtime++;
int preempt = policy->tick(p);     // the policy decides: 1 = take the CPU away
if (preempt)
  yield(ENQ_PREEMPT);              // p back in the queue, sched() → swtch → scheduler
usertrapret();                     // runs when p is scheduled again
```

Here `epc` is **not** increased by 4: the program was interrupted before
executing the instruction at `sepc` and must execute it on return.

```
 U  the program is computing
 ─────────────────── timer interrupt → uservec ────────────────────────────────
 S  usertrap: scause = timer
      clockintr():   reprograms the timer, ticks++,
                     releases held jobs, reads the keyboard,
                     wakes up whoever finished sleep, MLFQ boost
      p->runtime++
      policy->tick(p) == 1 ?  ──yes──►  yield(): p into the queue, sched() → scheduler
                     │ no
      usertrapret → the program resumes where it was interrupted
```

### 5.6 The complete protocol, as in OSTEP Figure 6.3

Process A is interrupted by the timer and the CPU goes to process B:

| Hardware | Kernel (S-mode) | Program (U-mode) |
|---|---|---|
| | **at boot:** `trapinit` writes `stvec`; `timerinit` requests the first tick | |
| | creates A (`allocproc`, `kexec`); `scheduler` picks A, `swtch` → `forkret` → `usertrapret` → `userret` → `sret` | |
| mode ← U, `pc` ← `sepc` | | A runs |
| **timer interrupt:** `sepc` ← `pc`, `SPP` ← U, `SIE` ← 0, mode ← S, `pc` ← `stvec` | | |
| | `uservec` saves A's registers in `A->tf`, switches to A's kernel stack | |
| | `usertrap` → `clockintr`; `policy->tick(A)` = 1 → `yield` | |
| | `swtch(&A->ctx, &cpu0.ctx)`: saves A's kernel registers, resumes the scheduler | |
| | `scheduler`: `pick` → B; `kvmuse(B->pagetable)`; `swtch(&cpu0.ctx, &B->ctx)` | |
| | B resumes inside **its own** `usertrap`, where it had stopped → `usertrapret` → `userret` → `sret` | |
| mode ← U, `pc` ← B's `sepc` | | B runs |

There are two register saves, as in OSTEP: the **trapframe** (user
registers, saved by `uservec`) and the **context** (kernel registers, saved
by `swtch`). See the table in §8.

### 5.7 Exceptions: protection in action

If the program does something forbidden (illegal instruction, access to a
page without the `U` bit, a write to code), the CPU traps with
`scause` = 2, 12, 13 or 15. `usertrap` has no case for these causes, so it prints:

```
[kernel] pid 5 (prog): store page fault, sepc=0x40001010 stval=0x80200000: process killed
```

and calls `kexit(-1)`. The kernel stays up and the shell gets the exit
status from `wait`. This is OSTEP's answer to the question "what happens
if a process tries to do something it shouldn't".

### 5.8 The first entry into user mode

At boot there is no trap to "return" from: the kernel **fakes** one (OSTEP
calls it the return-from-trap at boot). `allocproc()` sets
`ctx.ra = forkret` and `ctx.sp` = top of the kernel stack; `kexec()` sets in
the trapframe `epc` = the program's entry address, `sp` = user stack,
`a0`/`a1` = `argc`/`argv`. When the scheduler does `swtch` to the new
process, `swtch`'s final `ret` jumps to `forkret()`, which calls
`usertrapret()`: from there on the path is identical to returning from a
system call. Every child created by `fork` starts the same way, with
`a0` = 0 in the trapframe.

### 5.9 `kernelvec`: traps inside the kernel

`kernelvec` handles traps that arrive while already in S-mode. In GlassOS
this happens only in the scheduler's idle loop, the only place in the kernel
with interrupts on. It saves the temporary registers on the current stack,
calls `kerneltrap()` (which handles only the timer: any other cause is a
kernel bug and produces a `panic`), restores them and does `sret`.

---

## 6. System calls, interrupts and the console

§5 explains the **mechanism** a program uses to enter the kernel. This
section lists **what** it can ask for (the system calls), **which events**
interrupt the CPU (the interrupts) and how GlassOS's only device, the UART,
works.

### 6.1 The 14 system calls

The numbers are in `include/syscall.h` (shared by the kernel and the programs),
the user functions in `user/usys.S` (one per call: `li a7, N; ecall; ret`), the
prototypes in `user/user.h`. The dispatch is the `switch` in `syscall()` in
`kernel/syscall.c`.

| No. | Call (user side) | In the kernel | What it does | OSTEP |
|---|---|---|---|---|
| 1 | `exit(status)` | `kexit` | ends the process: it becomes a ZOMBIE and wakes up the parent. Does not return | ch. 5 |
| 2 | `fork()` | `kfork` | copies memory and registers; 0 to the child, the child's pid to the parent | ch. 5 |
| 3 | `wait(&status)` | `kwait` | waits for a ZOMBIE child, copies its exit status and frees its memory | ch. 5 |
| 4 | `exec(name, argv)` | `sys_exec` → `kexec` | replaces memory with a program from `progtab`; copies the arguments with `copyinstr` | ch. 5 |
| 5 | `getpid()` | `p->pid` | the process's pid | ch. 4 |
| 6 | `write(fd, buf, n)` | `sys_write` | fd 1 and 2 only: copies `buf` in 128-byte chunks with `copyin` and sends it to the UART | ch. 6 |
| 7 | `read(fd, buf, n)` | `console_read` | fd 0 only: blocks until a whole line is ready, then copies it with `copyout` | ch. 6 |
| 8 | `sleep(n)` | `sys_sleep` | blocks for `n` ticks (SLEEPING state) | ch. 4 |
| 9 | `uptime()` | `ticks` | ticks since boot | |
| 10 | `yield()` | `yield` | gives up the CPU voluntarily (YIELD event) | ch. 6 |
| 11 | `getruntime()` | `p->runtime` | CPU ticks used by the process | ch. 7 |
| 12 | `sysctl(key, a, b)` | `sched_ctl` | the scheduler and trace "knobs" (§6.2) | ch. 7-9 |
| 13 | `ps()` | `procdump` | prints the process table and the free pages | |
| 14 | `halt()` | `sbi_shutdown` | powers the machine off with OpenSBI's SRST extension; QEMU exits | |

Common rules:
- the number goes in `a7`, the arguments in `a0`-`a5`, the result comes back in `a0`;
- -1 means an error (invalid pointer, unsupported fd, no such program);
- an unknown number does not crash the kernel: it prints
  `unknown system call` and returns -1;
- addresses passed by the program are never used as pointers: they always go
  through `copyin`, `copyout` or `copyinstr` (§4.7).

All file-related calls are missing (`open`, `close`, `dup`, `pipe`, `link`,
`unlink`...), as well as `kill` and `sbrk`: there is no file system and no
dynamic memory yet. They come with blocks 2 (`sbrk`), 3 (`clone`, locks) and
5 (files).

### 6.2 `sysctl`: one call, many knobs

Instead of adding a system call for every parameter, GlassOS uses a single one
with a key (`SC_*` in `include/syscall.h`). The shell's `sched` and `trace`
commands and the `t=300 job ...` syntax all go through it.

| Key | Arguments | Effect |
|---|---|---|
| `SC_POLICY` | `a` = policy (`SP_FIFO` ... `SP_LOTTERY`) | switches policy; the queues are rebuilt |
| `SC_QUANTUM` | `a` = ticks | time quantum (RR, MLFQ, lottery) |
| `SC_ALLOT` | `a` = quanta | MLFQ allotment per level |
| `SC_BOOST` | `a` = ticks (0 = never) | MLFQ boost period |
| `SC_LEVELS` | `a` = number | MLFQ queues |
| `SC_STAY` | `a` = 0 or 1 | 1 = the old, gameable MLFQ rule 4 |
| `SC_SEED` | `a` = seed | lottery random number generator |
| `SC_TICKETS` | `a` = pid, `b` = tickets | lottery tickets |
| `SC_HINT` | `a` = pid, `b` = length | the SJF and STCF "oracle" |
| `SC_BURST` | `a` = ticks | burst declared by the process (§5.5, job ends on the tick) |
| `SC_GATE` | `a` = 0 or 1 | the shell's gate: holds new processes back (HELD) |
| `SC_TRACE` | `a` = 0 or 1 | turns the `@` lines on or off |
| `SC_SHOW` | | prints the scheduler configuration |

### 6.3 How to add a system call

Four files, for example for `getppid()`:

1. `include/syscall.h`: `#define SYS_getppid 15` and `SYS_COUNT` to 15;
2. `user/usys.S`: `SYSCALL(getppid)`;
3. `user/user.h`: `int getppid(void);`
4. `kernel/syscall.c`: `case SYS_getppid: r = p->parent ? p->parent->pid : 0; break;`

The Makefile rebuilds everything; the `[boot] trap` line will show 15 calls.

### 6.4 Interrupt sources

RISC-V has three kinds of interrupts for S-mode. GlassOS enables **only one**:
in `timerinit()` it turns on just the `STIE` bit of `sie`.

| Kind | `scause` | In GlassOS |
|---|---|---|
| **Timer** (STI) | interrupt, code 5 | **yes**: 100 per second (1 tick = 10 ms), requested from OpenSBI with `sbi_set_timer` |
| Software (SSI) | interrupt, code 1 | no: it lets CPUs talk to each other, it comes with multicore (block 3) |
| External (SEI), from devices through the PLIC controller | interrupt, code 9 | no: the UART is polled; device interrupts are planned for block 4 |

The other traps are **exceptions**, caused by the instruction being executed:

| `scause` | Exception | What GlassOS does |
|---|---|---|
| 8 | `ecall` from U-mode | system call (§5.4) |
| 2 | illegal instruction | kills the process (§5.7) |
| 12, 13, 15 | instruction, load, store page fault | kills the process (§5.7) |
| any | exception inside the kernel | `panic` |

The timer interrupt can arrive in only two places: while a user program runs
(`uservec` → `usertrap`) or in the scheduler's idle loop
(`kernelvec` → `kerneltrap`). Everywhere else in the kernel interrupts are off
(§5.5). `uptime()` counts ticks since boot, `getruntime()` the ticks in which
the process was running.

### 6.5 The UART: the only device

```
[boot] uart     ch. 36    16550 at 0x10000000, polled, set up by OpenSBI
```

The UART (Universal Asynchronous Receiver-Transmitter) is a serial port: it is
the channel everything you see and type goes through.

**Why the UART.**
- It is the simplest device: the 16550 on QEMU's `virt` machine is driven
  through three registers at fixed addresses, and `kernel/uart.c` is about
  thirty lines. A real screen and keyboard would need a framebuffer driver,
  fonts, the keyboard protocol.
- QEMU with `-nographic` (in the Makefile) connects the UART to the terminal's
  stdin and stdout: typing in the terminal is like typing on a keyboard
  attached to the serial port. That is why `tools/run.sh` can pipe the demo
  commands in and save the output.
- It is already set up: OpenSBI uses it for its banner, so speed and format
  are configured. `uartinit()` programs nothing.
- Real systems have a serial console too (on Linux `console=ttyS0`), because
  it works before any other driver.

**The registers used** (`UART0` = `0x10000000`, mapped by entry 0 of the
kernel page table, §4.4):

| Register | Offset | Use |
|---|---|---|
| `THR` (Transmit Holding Register) | 0, on write | the byte to transmit |
| `RHR` (Receive Holding Register) | 0, on read | the byte received |
| `LSR` (Line Status Register) | 5 | bit 0 = a byte has arrived; bit 5 = ready to transmit |

**Polling, not interrupts.** The driver checks `LSR` in a loop:
`uart_putc` waits for bit 5 to be 1 and then writes `THR` (turning `\n` into
`\r\n` for the terminal); `uart_getc` returns `RHR` if bit 0 is 1, otherwise
-1. Using interrupts would require programming the PLIC, a handler for the
UART interrupt and a buffer: that is the material of chapter 36 (polling
versus interrupts), left for block 4.

**A character's journey out** (`printf` in a program):

```
 U  printf → write(1, buf, n) → ecall
 S  sys_write: copyin in 128-byte chunks → uart_putc for each byte
    uart_putc: waits for LSR bit 5 → writes THR
 QEMU  the byte appears on the terminal
```

The kernel writes to the UART too, with `kprintf`: `[boot]` messages, `@`
trace lines, `ps`, `panic`.

**A character's journey in** (`kernel/console.c`):

```
 QEMU   you press a key: the byte enters the UART's receive queue
        (it stays there until someone reads it)
 U      the shell calls read(0, buf, n)
 S      console_read: no line ready → reader_waiting = 1, sleep
 S      on every tick, clockintr → console_poll():
          is anyone waiting? yes → reads RHR while bytes are available:
            echoes the character to the terminal, handles backspace,
            appends it to the line buffer (128 characters)
          '\n' arrived → line ready → wakeup
 S      console_read wakes up → copyout of the line into the shell's buffer
 U      read returns the number of bytes
```

Two consequences worth noting:
- echo and reading happen on the tick, so with a delay of at most 10 ms,
  which you cannot notice when typing;
- `console_poll` reads the UART **only if someone is waiting for input**.
  While a job runs, commands typed ahead stay in the UART's queue and the
  shell gets them when it asks for a line again. This is how the demos can
  send all their commands at once.

---

## 7. The main files

Line counts are approximate. ★ = read these first.

### Boot and traps (OSTEP ch. 6)

| File | Lines | Role | Key functions |
|---|---|---|---|
| `kernel/entry.S` | 23 | first code executed | `_entry` |
| `kernel/main.c` | 39 | initialization sequence | `main` |
| ★ `kernel/trap.c` | 122 | handling of system calls, timer and exceptions | `usertrap`, `usertrapret`, `kerneltrap`, `clockintr` |
| ★ `kernel/kernelvec.S` | 128 | saving and restoring registers on traps | `uservec`, `userret`, `kernelvec` |
| `kernel/syscall.c` | 89 | system call table | `syscall`, `sys_exec`, `sys_write` |

### Processes and scheduling (OSTEP ch. 4-9)

| File | Lines | Role | Key functions |
|---|---|---|---|
| ★ `kernel/proc.h` | 61 | `struct proc`, `trapframe`, `context` | |
| ★ `kernel/proc.c` | 292 | process life cycle and scheduler loop | `scheduler`, `kfork`, `kexit`, `kwait`, `sleep`, `wakeup`, `yield` |
| ★ `kernel/swtch.S` | 35 | the context switch | `swtch` |
| `kernel/exec.c` | 127 | ELF program loader | `kexec` |
| `kernel/sched.h` | 43 | policy interface | `struct sched_policy` |
| `kernel/sched.c` | 173 | queues, policy switching, `sysctl` | `sched_ctl`, `q_push`, `q_pop` |
| `kernel/sched_fifo.c` | 13 | FIFO (ch. 7) | |
| `kernel/sched_sjf.c` | 43 | SJF and STCF (ch. 7) | `pick`, `stcf_tick` |
| `kernel/sched_rr.c` | 22 | round robin (ch. 7) | `tick` |
| ★ `kernel/sched_mlfq.c` | 90 | MLFQ with the 5 rules (ch. 8) | `tick`, `global_tick` |
| `kernel/sched_lottery.c` | 56 | lottery (ch. 9) | `pick` |

### Memory (OSTEP ch. 17-20)

| File | Lines | Role | Key functions |
|---|---|---|---|
| `kernel/kalloc.c` | 43 | physical page allocator with a free list | `kinit`, `kalloc`, `kfree` |
| `kernel/vm.c` | 205 | Sv39 page tables and kernel/user copies | `walk`, `uvmcopy`, `uvmfree`, `copyin`, `copyout` |
| `kernel/riscv.h` | 54 | control registers (CSRs) and PTE macros | |

### Devices and support

| File | Role |
|---|---|
| `kernel/uart.c` | 16550 serial driver, polled |
| `kernel/console.c` | reads a line from the keyboard, with echo |
| `kernel/sbi.c` | calls into OpenSBI: timer and power-off |
| `kernel/printf.c` | `kprintf`, `panic` and `trace` (the `@ ...` lines) |
| `kernel/param.h` | constants: number of processes, addresses, timer frequency |
| `kernel/defs.h` | prototypes of all kernel functions |

### User space

| File | Role |
|---|---|
| `user/start.S` | `_start`: calls `main(argc, argv)` and then `exit` |
| `user/usys.S` | one function per system call: `li a7, N; ecall; ret` |
| `user/ulib.c` | mini C library: strings, `printf`, `burn` |
| ★ `user/sh.c` | the shell: `fork`, `exec`, `wait`, built-in commands |
| `user/init.c` | first process: starts the shell and adopts orphans |
| `user/job.c`, `iojob.c`, `cpu.c`, `forkdemo.c` | workloads for the demos |

---

## 8. Data structures

### `struct proc` (`kernel/proc.h`)

```c
struct proc {
  enum procstate state;     // UNUSED, USED, HELD, RUNNABLE, RUNNING, SLEEPING, ZOMBIE
  int pid;  char name[16];  struct proc *parent;
  void *chan;               // what it sleeps on
  pagetable_t pagetable;    // its memory
  struct trapframe tf;      // user registers, saved on every trap
  struct context ctx;       // kernel registers, saved by swtch
  uint64 t_arrive, t_first, t_end, runtime;   // statistics for the metrics
  int level, tickets; long hint; ...          // policy fields
};
```

All processes live in a fixed array, `procs[32]`. Each process also has
an 8 KB kernel stack.

### Two sets of saved registers

| | `trapframe` | `context` |
|---|---|---|
| When it is saved | the program enters the kernel (trap) | the kernel gives up the CPU (`swtch`) |
| Who saves it | `uservec` in `kernelvec.S` | `swtch` in `swtch.S` |
| How many registers | all 31 + `epc` (where to resume) | 14 (`ra`, `sp`, `s0`-`s11`) |
| What it is for | returning to the user program | returning into the kernel, where it left off |

### Process states

```
           fork()                  picked by the scheduler
 [HELD] ──────────► [RUNNABLE] ─────────────────────► [RUNNING]
                     ▲     ▲  ◄──── tick: the policy ──┘ │  │
                     │     │        takes the CPU away   │  │
                     │     └──── wakeup ◄── [SLEEPING] ◄─┘  │  sleep, wait, read
                                                            │
                                         exit() ──► [ZOMBIE] ──► parent's wait() ──► [UNUSED]
```

`HELD` is the state of processes held back by the shell's "gate": with
`job 30 & job 5` they are all released together at the start of the next tick.

### `struct sched_policy` (`kernel/sched.h`)

```c
struct sched_policy {
  const char *name;
  void (*init)(void);                        // empties the queues
  void (*enqueue)(struct proc *p, int why);  // p becomes ready
  struct proc *(*pick)(void);                // picks the next one
  int (*tick)(struct proc *cur);             // on every tick: 1 = take the CPU away
  void (*global_tick)(void);                 // optional (MLFQ boost)
};
```

The scheduler loop knows only these five functions: each policy is
a "plugin" in its own file.

---

## 9. The fundamental paths

The system call and the timer interrupt are described step by step in §5.

### 9.1 Context switch

```
 process A (in the kernel)        scheduler (stack0)                process B
 ─────────────────────────        ──────────────────                ─────────
 yield() / sleep() / exit()
 sched():
   swtch(&A->ctx, &cpu.ctx) ───►  returns from its swtch
                                  kvmuse(kernel_pt)
                                  p = policy->pick()   → B
                                  kvmuse(B->pagetable)  (+ sfence.vma)
                                  swtch(&cpu.ctx, &B->ctx) ───────►  returns from
                                                                     its swtch
```

`swtch` saves 14 registers in the old process's `context`, loads the new one's
and does `ret`. Since `ra` and `sp` have changed, that `ret` continues in the
other process's code.

### 9.2 `fork`, `exec`, `exit`, `wait`

```
 kfork()   allocproc() → new struct proc, pid, kernel stack, empty page table
           uvmcopy()   → copies the parent's memory page by page
           child tf = parent tf, but a0 = 0   (the child sees fork() == 0)
           HELD if the gate is closed, otherwise RUNNABLE

 kexec()   looks up the program in progtab, checks the ELF header
           new page table: one ELF segment at a time (uvmmap + copy)
           4-page stack with argv; epc = entry address
           replaces the old page table and frees it

 kexit()   orphans go to init; state ZOMBIE; wakes up the parent
 kwait()   finds a ZOMBIE child → copies the exit code → freeproc()
           (memory is freed here: the exiting process is still using its page table)
```

### 9.3 How to observe everything: the trace

With `trace on`, the kernel calls `trace()` at every decision point and prints
lines like `@ t=48 cpu=0 RUN pid=4 level=0`. `tools/gantt.py` reads them, rebuilds
for each job the intervals in which it was running, ready or blocked, and
computes response time, turnaround and wait time (ch. 7).

| Event | Where it comes from | Meaning |
|---|---|---|
| `ARRIVE` | `make_runnable` | a process enters the queue for the first time |
| `RUN` | `scheduler` | a process gets the CPU |
| `PREEMPT` / `YIELD` | `yield` | loses the CPU / gives it up |
| `BLOCK` / `WAKE` | `sleep` / `make_runnable` | blocks / becomes ready again |
| `EXEC`, `SPAWN`, `EXIT` | `kexec`, `kfork`, `kexit` | life cycle |
| `PRIO`, `BOOST`, `LOTTERY` | MLFQ and lottery policies | policy decisions |

---

## 10. Review questions

1. Why is the kernel linked at address `0x80200000` and not at `0x80000000`?
2. What would happen if `_entry` did not clear `.bss`?
3. What is the difference between `trapframe` and `context`? Who saves each one?
4. Why does `usertrap` add 4 to `epc` for system calls but not for the timer?
5. The first process is not created by `fork`: how does it get to user mode?
6. Why is the memory of a terminated process freed in `wait` and not in `exit`?
7. How is a program unable to read kernel memory, if the kernel is mapped in its page table?
8. In which function does a policy decide to take the CPU away from a process? And who calls it?
9. Why does block 1 need no locks?
10. Why does `uservec` start with `csrrw a0, sscratch, a0` instead of saving the registers right away?
11. Why is the first thing `usertrap` does to write `kernelvec` into `stvec`?
12. User memory is mapped even while the kernel runs: why does `sys_write` use `copyin` instead of reading `buf` directly?
13. After `csrw satp` in `kvminit` paging is on: why is the next instruction found, instead of causing a page fault?
14. At boot there are 32137 free pages; with the shell at the prompt, 32115. Where does the difference come from?
15. What happens if a program executes `ecall` with `a7` = 99?
16. Why does `console_poll` read the UART only when someone is waiting for input?
17. Which interrupts are enabled in GlassOS? How does a key press reach the kernel?

<details>
<summary><b>Answers</b></summary>

1. Because OpenSBI sits from `0x80000000` to about `0x80060000` and protects
   its own memory. By convention OpenSBI jumps to `0x80200000` (you can see it
   in the "Domain0 Next Address" line at boot).
2. Global variables would start with random values: for example `kalloc`'s
   free list or the process states in `procs[]`. C guarantees that globals
   start at zero, and here there is no operating system underneath to do it.
3. The `trapframe` holds all the user program's registers and is saved by
   `uservec` when the program enters the kernel. The `context` holds only the
   kernel's 14 callee-saved registers and is saved by `swtch` when the kernel
   gives the CPU to another process.
4. After a system call the program must resume at the instruction **after**
   `ecall` (every instruction is 4 bytes long). With the timer, the program
   was interrupted in the middle of its work and must execute exactly the
   instruction it had not yet executed.
5. `userinit()` creates the `struct proc` and loads `init` with `kexec()`. Its
   `context` has `ra = forkret`, so on the first `swtch` the scheduler
   "returns" into `forkret()`, which calls `usertrapret()`: this executes `sret`
   to the program's entry address.
6. During `exit` the process is still running and using its own page table
   (the one written in `satp`) and its own kernel stack. It cannot free them
   while using them: the parent does it in `wait`.
7. Kernel pages do not have the **U** bit. The hardware raises an exception
   if code in user mode accesses a page without U, and the kernel kills
   the process.
8. In the policy's `tick` function (for example `tick` in `sched_rr.c`).
   `usertrap` in `trap.c` calls it on every timer interrupt; if it returns 1,
   `usertrap` calls `yield()`.
9. There is only one CPU, and the kernel runs with interrupts off, except in
   the scheduler's idle loop, where it touches no shared structures. So two
   executions of kernel code can never overlap. In block 3, with multiple
   CPUs, this guarantee goes away.
10. To save the registers you need a register holding the address of the
    trapframe, but all 31 hold program values that must not be lost.
    `csrrw` swaps `a0` with `sscratch` in a single instruction, where
    `usertrapret` had put the trapframe's address: now `a0` points to the
    trapframe and the old `a0` is safe in `sscratch`.
11. Because `uservec` is only for traps coming from U-mode: it assumes that
    `sscratch` holds the trapframe and that the stack must be switched. If a
    trap happened in the kernel with `stvec` still set to `uservec`, the
    kernel would overwrite the trapframe with its own registers. `kernelvec`
    saves on the current stack instead.
12. For security: `buf` could be a kernel address (mapped in every process)
    and the kernel would end up reading or writing protected memory on the
    program's behalf. `copyin` accepts only addresses in the user gigabyte
    with the `U` and `R` bits. Also, with `sstatus.SUM` = 0, S-mode cannot
    access pages with the `U` bit.
13. Because RAM is identity-mapped: the `pc` was a physical address, and the
    same number used as a virtual address leads to the same physical page.
14. 22 pages: 1 for `kernel_pt`; 10 for `init` (4 for tables, code,
    constants, 4 for the stack); 11 for `sh` (the same plus a data page).
    The copy of `init` made by `fork` to create the shell was freed by
    `exec("sh")`.
15. `syscall()` does not find the number in the `switch`: it prints
    `unknown system call`, puts -1 in `tf->a0` and the program goes on.
    The kernel never trusts the values coming from the program.
16. So that characters typed while a job runs stay in the UART's queue and
    reach the shell in the right order when it asks for the next line. If
    the kernel always read them, it would have to keep them in a buffer of
    its own and echo them in the middle of the job's output.
17. Only the timer interrupt (the `STIE` bit of `sie`). A key press generates
    no interrupt: the byte stays in the UART until `console_poll`, called by
    `clockintr` on every tick, reads it from `RHR`. This is polling, with a
    delay of at most 10 ms.

</details>
