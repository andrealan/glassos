*English | [Italiano](internals-block1.it.md)*

# GlassOS, block 1: internals handout

This handout describes how block 1 of GlassOS works inside:
- how the kernel image is built;
- how boot happens, step by step;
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
├── kernel/     the kernel (about 1950 lines of C and assembly)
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
 ┌─ kernel/main.c: main() ──────────────────────────────────────────────────┐
 │  kprintf    "GlassOS - a glass-box operating system for OSTEP"           │
 │  kinit()       kalloc.c  all free RAM into a free list of pages          │
 │  kvminit()     vm.c      kernel page table; turns on Sv39                │
 │  procinit()    proc.c    process table: all UNUSED                       │
 │  sched_init()  sched.c   initial policy: round robin, quantum 1          │
 │  trapinit()    trap.c    stvec = kernelvec (where to jump on traps)      │
 │  timerinit()   trap.c    first timer interrupt in 10 ms; enables it      │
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

### Memory after boot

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

Each process has a 3-level Sv39 page table. The entries of the root table are used like this:
- **0**: devices, a kernel gigapage;
- **1**: the process's memory, 4 KB pages;
- **2**: all of RAM, identity-mapped, a kernel gigapage.

Entries 0 and 2 are the same in every process, so entering the kernel needs no page table switch.

---

## 4. The main files

Line counts are approximate. ★ = read these first.

### Boot and traps (OSTEP ch. 6)

| File | Lines | Role | Key functions |
|---|---|---|---|
| `kernel/entry.S` | 23 | first code executed | `_entry` |
| `kernel/main.c` | 16 | initialization sequence | `main` |
| ★ `kernel/trap.c` | 116 | handling of system calls, timer and exceptions | `usertrap`, `usertrapret`, `kerneltrap`, `clockintr` |
| ★ `kernel/kernelvec.S` | 128 | saving and restoring registers on traps | `uservec`, `userret`, `kernelvec` |
| `kernel/syscall.c` | 89 | system call table | `syscall`, `sys_exec`, `sys_write` |

### Processes and scheduling (OSTEP ch. 4-9)

| File | Lines | Role | Key functions |
|---|---|---|---|
| ★ `kernel/proc.h` | 61 | `struct proc`, `trapframe`, `context` | |
| ★ `kernel/proc.c` | 287 | process life cycle and scheduler loop | `scheduler`, `kfork`, `kexit`, `kwait`, `sleep`, `wakeup`, `yield` |
| ★ `kernel/swtch.S` | 35 | the context switch | `swtch` |
| `kernel/exec.c` | 114 | ELF program loader | `kexec` |
| `kernel/sched.h` | 43 | policy interface | `struct sched_policy` |
| `kernel/sched.c` | 162 | queues, policy switching, `sysctl` | `sched_ctl`, `q_push`, `q_pop` |
| `kernel/sched_fifo.c` | 13 | FIFO (ch. 7) | |
| `kernel/sched_sjf.c` | 43 | SJF and STCF (ch. 7) | `pick`, `stcf_tick` |
| `kernel/sched_rr.c` | 22 | round robin (ch. 7) | `tick` |
| ★ `kernel/sched_mlfq.c` | 90 | MLFQ with the 5 rules (ch. 8) | `tick`, `global_tick` |
| `kernel/sched_lottery.c` | 56 | lottery (ch. 9) | `pick` |

### Memory (OSTEP ch. 17-20)

| File | Lines | Role | Key functions |
|---|---|---|---|
| `kernel/kalloc.c` | 41 | physical page allocator with a free list | `kinit`, `kalloc`, `kfree` |
| `kernel/vm.c` | 203 | Sv39 page tables and kernel/user copies | `walk`, `uvmcopy`, `uvmfree`, `copyin`, `copyout` |
| `kernel/riscv.h` | 53 | control registers (CSRs) and PTE macros | |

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

## 5. Data structures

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

## 6. The fundamental paths

### 6.1 System call: `write(1, "hello", 5)`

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

### 6.2 Timer interrupt (every 10 ms)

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

### 6.3 Context switch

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

### 6.4 `fork`, `exec`, `exit`, `wait`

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

### 6.5 How to observe everything: the trace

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

## 7. Review questions

1. Why is the kernel linked at address `0x80200000` and not at `0x80000000`?
2. What would happen if `_entry` did not clear `.bss`?
3. What is the difference between `trapframe` and `context`? Who saves each one?
4. Why does `usertrap` add 4 to `epc` for system calls but not for the timer?
5. The first process is not created by `fork`: how does it get to user mode?
6. Why is the memory of a terminated process freed in `wait` and not in `exit`?
7. How is a program unable to read kernel memory, if the kernel is mapped in its page table?
8. In which function does a policy decide to take the CPU away from a process? And who calls it?
9. Why does block 1 need no locks?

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

</details>
