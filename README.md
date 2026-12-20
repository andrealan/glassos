# GlassOS

*English | [Italiano](README.it.md)*

A "glass box" toy operating system for demonstrating the concepts of
[OSTEP](https://pages.cs.wisc.edu/~remzi/OSTEP/) live. It runs on 64-bit
RISC-V inside QEMU, is written in C (about 2000 lines of kernel), and every
important event is printed on the serial console as a trace line. A Python
script turns the trace into a Gantt chart and the book's metrics, and prints
the OSTEP simulator command that models the same experiment.

This is **block 1** (lectures 1-3): processes, `fork/exec/wait`, traps,
the timer, context switches and five scheduling policies that can be swapped
while the system is running.

- [Requirements](#requirements)
- [Usage](#usage)
- [Comparison with the OSTEP simulators](#comparison-with-the-ostep-simulators)
- [How block 1 works](#how-block-1-works)
- [File map](#file-map)
- [OSTEP chapters and GlassOS components](#ostep-chapters-and-glassos-components)
- [Internals handout](docs/internals-block1.md): boot, memory initialization, limited direct execution, system calls, interrupts and the UART, main files, data structures, review questions
- [Next blocks](#next-blocks)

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

## Usage

```bash
make qemu
```

This starts the shell. Exit with `halt`, or with Ctrl-A followed by x.

```text
glass$ help
glass$ sched mlfq levels=3 q=2 allot=2 boost=20
glass$ trace on
glass$ job 30 & iojob 1 3 10
glass$ ps
```

There is no file system yet (it arrives in block 5), so commands such as `ls`
do not exist: the available programs are the ones listed by `help`.

### Demos

The ready-made demos live in `demos/` and run a sequence of shell commands:

```bash
make demo D=demos/fifo-sjf.txt
```

Each demo prints the Gantt chart in the terminal and creates `out/<demo>.log`
(the full output) and `out/<demo>.html` (a graphical Gantt chart, ready to
project in class).

| Demo | Lecture | What it shows |
|---|---|---|
| `block1-tour.txt` | 1-3 | **The whole block in one run**: processes, fork, FIFO, SJF, RR, MLFQ, lottery. A presenter's guide is in [`docs/demo-block1.md`](docs/demo-block1.md) |
| `virtualization.txt` | 1-2 | `cpu A & cpu B & cpu C` (OSTEP ch. 2), `forkdemo` (ch. 5), `ps` |
| `fifo-sjf.txt` | 3 | The FIFO convoy effect and how SJF fixes it (ch. 7) |
| `rr.txt` | 3 | Response time versus turnaround: SJF, RR with quantum 1 and 5 (ch. 7) |
| `mlfq.txt` | 3 | Demotion, starvation, boost, a job that games the scheduler (ch. 8, fig. 8.3-8.6) |
| `lottery.txt` | 3 | Tickets, unfairness, long jobs versus short jobs (ch. 9, fig. 9.2) |

A new demo is just a text file of shell commands. Lines starting with `#`
are comments and show up in the log.

### Shell commands

| Command | Effect |
|---|---|
| `sched` | show the current policy |
| `sched fifo\|sjf\|stcf\|rr\|mlfq\|lottery [q=N] [allot=N] [boost=N] [levels=N] [stay=0\|1] [seed=N]` | switch policy on the fly |
| `trace on\|off` | turn the trace on or off |
| `ps` | process table and free memory |
| `A & B & C` | start several programs that arrive **in the same tick** |
| `t=N prog` | give `prog` N lottery tickets |
| `echo`, `help`, `halt` | |

User programs:

| Program | What it does |
|---|---|
| `job N` | uses N ticks of CPU and exits: the "job" of the simulators |
| `iojob C I R` | R times: C ticks of CPU, then I ticks of I/O |
| `cpu STR [N]` | `cpu.c` from chapter 2: prints STR every second |
| `forkdemo` | `p2.c` from chapter 5: fork and wait |

1 tick = 10 ms. All durations are in ticks, like the time units of the simulators.

### Debugging

```bash
make qemu-gdb
```

In another terminal:

```bash
gdb-multiarch build/kernel.elf -ex 'target remote :1234'
```

`build/kernel.asm` contains the kernel disassembly interleaved with the C source.

## Comparison with the OSTEP simulators

The demo experiments were checked against
[ostep-homework](https://github.com/remzi-arpacidusseau/ostep-homework):

| Experiment | GlassOS | Simulator |
|---|---|---|
| FIFO, jobs 30,5,5 | response 21.67, turnaround 35.00 | `scheduler.py`: identical |
| SJF, jobs 30,5,5 | response 5.00, turnaround 18.33 | identical |
| SJF, jobs 20,20,20 | turnaround 40.00 | identical |
| RR q=1, jobs 20,20,20 | response 1.00, turnaround 59.00 | identical |
| RR q=5, jobs 20,20,20 | response 5.00, turnaround 55.00 | identical |
| MLFQ, experiments 1-4 of `mlfq.txt` | | `mlfq.py`: identical |
| MLFQ with `stay=0` and I/O (experiment 5) | turnaround 51 and 70 | `mlfq.py`: 48 and 71 |

With `stay=0` and I/O, the few-tick differences come from the order in which
`mlfq.py` handles the end of an I/O relative to the quantum: a good question
for students. The lottery uses a different random number generator, so compare
the trend (unfairness approaching 1 with long jobs), not individual ticks.

## How block 1 works

Block 1 covers the first part of OSTEP, **CPU virtualization** (chapters 4-9).
The explanation follows four questions: who runs what, how a process lives,
what happens on every tick, and how to observe all of it.

### 1. The three privilege levels

```
┌─────────────────────────────────────────┐
│ U-mode   init, sh, job, cpu ...         │  user programs
├─────────────────────────────────────────┤
│ S-mode   GlassOS kernel                 │  "our" operating system
├─────────────────────────────────────────┤
│ M-mode   OpenSBI (the firmware)         │  acts as the BIOS: timer, shutdown
├─────────────────────────────────────────┤
│ QEMU     an emulated RISC-V machine     │  CPU, 128 MB RAM, UART
└─────────────────────────────────────────┘
```

The RISC-V processor has three modes: Machine, Supervisor and User. They are
the "user mode" and "kernel mode" of chapter 6, plus a firmware level
underneath. A program in U-mode cannot touch the hardware: for anything at all
it has to ask the kernel.

**Boot** (`kernel/entry.S`, `kernel/main.c`):

1. OpenSBI jumps to `0x80200000`, where `_entry` lives. The "Domain0",
   "Boot HART"… lines you see at power-on are OpenSBI introducing itself.
2. `_entry` clears uninitialized memory, sets up a stack and calls `main()`.
3. `main()`:
   - puts all free RAM on a list of pages (`kalloc.c`);
   - turns on paging (`vm.c`);
   - programs the timer at 100 Hz, that is one interrupt every 10 ms;
   - creates the first process, `init`.

   Each step prints a `[boot]` line with the component, the OSTEP chapter and
   the real values (addresses, free pages, timer frequency...): see
   [What you see at boot](docs/internals-block1.md#what-you-see-at-boot).
4. From there it enters the scheduler loop and never leaves it.
5. `init` creates the shell `sh`. You start everything else.

### 2. The process (chapters 4-5)

A process is a `struct proc` (`kernel/proc.h`). It contains:

- **pid**, name, parent;
- **state**;
- **pagetable**: its private memory;
- **trapframe**: the program's registers, saved when it enters the kernel;
- **context**: the kernel's registers, saved when it gives up the CPU;
- **statistics**: arrival, first run, end, CPU used. They feed the chapter 7 metrics;
- **policy fields**: MLFQ level, tickets, declared length.

The states are those of figure 4.2 in the book, with two additions:

```
           fork()                     the scheduler picks it
 [HELD] ─────────────► [RUNNABLE] ───────────────────────► [RUNNING]
                          ▲   ▲   ◄─────────────────────────   │  │
                          │   │     tick: the policy            │  │
                          │   │     takes the CPU away          │  │
                          │   └──── wakeup ◄── [SLEEPING] ◄─────┘  │  sleep / wait / read
                          │                                        │
                                                   exit()  ──► [ZOMBIE] ──► the parent's wait() frees it
```

- **HELD** is the shell's "gate". With `job 30 & job 5 & job 5` the shell
  creates the three processes while holding them back, then releases them all
  at once, on the next tick boundary. They therefore arrive in the same tick,
  as in the simulators, where every job starts at t=0. Without the gate, the
  timer could start the first job before the second one exists; releasing
  mid-tick would charge the first job a whole tick of CPU for a fraction of one.
- **ZOMBIE**: the process has finished, but its parent has not yet collected
  its exit status with `wait()`.

**The four calls of chapter 5** (`proc.c`, `exec.c`):

- `fork()` copies the parent's memory page by page, and its registers. It
  returns 0 to the child and the child's pid to the parent.
- `exec()` throws the memory away and loads a new program (an ELF file), with
  its arguments on the stack. There is no file system yet: user programs are
  embedded in the kernel image (see `build/userprogs.S`).
- `exit()` turns the process into a zombie and wakes its parent.
- `wait()` waits for a zombie child and frees its memory.

With these four ingredients the shell (`user/sh.c`, function `runline`) works
like the Unix shell described in chapter 5.

### 3. Limited direct execution (chapter 6)

This is the heart of the block. The user program runs **directly** on the
CPU, at full speed. The kernel gets control back in only two cases.

**Case A: the program asks for something (a system call).** For example `write(1, "hello", 5)`:

```
 user:   li a7, SYS_write ; ecall            (user/usys.S)
            │  the processor switches to S-mode and jumps to uservec
 kernel: uservec      saves the 31 registers in the trapframe  (kernelvec.S)
         usertrap     works out the reason: an ecall            (trap.c)
         syscall      reads a7 and calls sys_write             (syscall.c)
         usertrapret  prepares the return
         userret      reloads the registers ; sret             (kernelvec.S)
            │  the processor returns to U-mode, at the instruction after ecall
 user:   continues, with the result in a0
```

**Case B: the program will not give up the CPU (timer interrupt).** A `job`
only computes and would never call the kernel. Every 10 ms the timer
interrupts it along the same path, but for a different reason:

```
usertrap → clockintr()       ticks++, wake sleepers, MLFQ boost if due
         → p->runtime++       CPU accounting
         → policy->tick(p)    THE POLICY DECIDES: take the CPU away? (1 = yes)
         → yield()            if yes: put p back in the queue and return to the scheduler
```

This is the book's "cooperative versus non-cooperative" approach. Without the
timer, `job 1000` would keep the CPU forever.

**The context switch** (`kernel/swtch.S`, `scheduler()` in `kernel/proc.c`):

```c
for (;;) {
    p = policy->pick();               // whose turn is it?
    if (!p) { wfi(); continue; }      // nobody: sleep until the next interrupt
    p->state = RUNNING;
    kvmuse(p->pagetable);             // switch to p's memory
    swtch(&cpu.ctx, &p->ctx);         // save the scheduler's registers, load p's
    // ...we come back here when p gives up the CPU
}
```

`swtch` is 29 assembly instructions: it saves 14 registers, loads 14 others
and executes `ret`. That `ret` "returns" into another process's code: that is
the whole trick behind figure 6.3.

**One CPU, non-interruptible kernel.** The kernel runs with interrupts off,
except in the scheduler's idle loop, so it needs no locks. This is on purpose:
in block 3 more CPUs are turned on and we see what breaks.

### 4. Policies are plugins (chapters 7-9)

The scheduler loop knows nothing about FIFO or MLFQ: it delegates everything to
a `struct sched_policy` (`kernel/sched.h`):

```c
struct sched_policy {
  const char *name;
  void (*init)(void);                          // empty the queues
  void (*enqueue)(struct proc *p, int why);    // p becomes ready
  struct proc *(*pick)(void);                  // choose the next one
  int (*tick)(struct proc *cur);               // on every tick: 1 = take the CPU from cur
  void (*global_tick)(void);                   // optional (e.g. MLFQ boost)
};
```

Each policy lives in its own short file:

| File | Lines | The idea in one sentence |
|---|---|---|
| `sched_fifo.c` | 13 | one queue; `tick` always returns 0, so nobody is ever interrupted |
| `sched_sjf.c` | 43 | `pick` chooses the shortest job; STCF also checks on every tick whether a shorter job is waiting |
| `sched_rr.c` | 22 | `tick` counts the quantum; when it runs out, the job goes to the back of the queue |
| `sched_mlfq.c` | 90 | the five rules of chapter 8, one block of code each, with comments |
| `sched_lottery.c` | 56 | add up the tickets, draw a number, walk the queue until the winner |

`sched mlfq q=2 ...` switches policy **while the system is running**: the
queues are rebuilt from the ready processes.

Two design choices worth knowing:

- **The oracle.** SJF needs to know how long each job is, but a real operating
  system cannot know that (the book says so in chapter 7). Here the shell
  tells it, by reading `30` from `job 30`.
- **Declared bursts.** `job 30` tells the kernel "I am about to use 30 ticks"
  (`sysctl(SC_BURST)`). If the job finishes exactly on a tick, the kernel does
  not take the CPU away a moment before it calls `exit`. Without this, RR with
  quantum 1 would give an average turnaround of 60 instead of 59.

**Exercise:** add stride scheduling (chapter 9.6) as a sixth policy. You need a
file `kernel/sched_stride.c`, an entry in `policies[]` in `kernel/sched.c`, one
in `polnames[]` in `user/sh.c`, and the constant `SP_STRIDE` in
`include/syscall.h`.

### 5. How to observe everything

With `trace on`, every kernel decision prints a line. This is a real excerpt
from `sched sjf` followed by `job 30 & job 5 & job 5`:

```
@ t=3 cpu=0 BATCH n=3                        the shell opens the gate
@ t=3 cpu=0 ARRIVE pid=3 name=sh tickets=100  the three jobs arrive (they have
@ t=3 cpu=0 ARRIVE pid=4 name=sh tickets=100  not called exec yet, so they
@ t=3 cpu=0 ARRIVE pid=5 name=sh tickets=100  are still called "sh")
@ t=3 cpu=0 BLOCK pid=2 why=wait             the shell waits for its children
@ t=3 cpu=0 RUN pid=4 level=0                SJF picks pid 4, one of the 5-tick jobs
@ t=3 cpu=0 EXEC pid=4 name=job args=5
@ t=8 cpu=0 EXIT pid=4 status=0 runtime=5    done after 5 ticks of CPU
@ t=8 cpu=0 WAKE pid=2
@ t=8 cpu=0 RUN pid=5 level=0                the other 5-tick job
@ t=8 cpu=0 EXEC pid=5 name=job args=5
@ t=13 cpu=0 EXIT pid=5 status=0 runtime=5
@ t=13 cpu=0 RUN pid=3 level=0               finally the 30-tick job
@ t=13 cpu=0 EXEC pid=3 name=job args=30
```

Possible events: `POLICY`, `BATCH`, `SPAWN`, `ARRIVE`, `EXEC`, `RUN`,
`PREEMPT`, `YIELD`, `BLOCK`, `WAKE`, `EXIT`, `PRIO`, `BOOST`, `LOTTERY`.
The `cpu` field is already there for block 3, when there will be more than one CPU.

`tools/gantt.py` reads these lines and rebuilds, for each job, the intervals
in which it was running, ready or blocked. From those it draws the Gantt chart
and computes response, turnaround and wait time with the chapter 7 formulas.
Every number in the chart therefore comes from a real kernel event, not from a model.

### Memory, minimal for now

Each process has its own Sv39 page table, but only because `fork` needs one:

- the kernel is mapped into every process without the U bit, so the program cannot touch it;
- user memory lives in the second gigabyte (code from `0x40001000`, stack below `0x80000000`);
- accessing an unmapped address kills the process with a "page fault".

Block 2 will make all of this observable and teachable (lectures 4-9).

### Suggested reading order

1. `kernel/proc.h`: what a process looks like
2. `user/sh.c`, function `runline`: fork, exec and wait seen from user space
3. `kernel/trap.c`: limited direct execution
4. `kernel/kernelvec.S` and `kernel/swtch.S`: the assembly, which is short
5. `scheduler()` in `kernel/proc.c`
6. `kernel/sched_rr.c`, then `kernel/sched_mlfq.c`

## File map

```text
kernel/
  entry.S         boot: OpenSBI jumps here in supervisor mode
  main.c          initialization
  kernelvec.S     trap entry (from the kernel and from user space) and return to user space
  trap.c          system calls, timer, exceptions: "limited direct execution" (ch. 6)
  swtch.S         the context switch (ch. 6)
  proc.c          processes, fork/exit/wait, sleep/wakeup, scheduler loop (ch. 4-6)
  sched.c         policy interface, sysctl
  sched_fifo.c    FIFO                              (ch. 7)
  sched_sjf.c     SJF and STCF                      (ch. 7)
  sched_rr.c      round robin                       (ch. 7)
  sched_mlfq.c    MLFQ with the book's five rules   (ch. 8)
  sched_lottery.c lottery                           (ch. 9)
  exec.c          ELF loader (ch. 5)
  vm.c            Sv39 paging, minimal              (ch. 18-20, expanded in block 2)
  kalloc.c        physical page allocator           (ch. 17)
  syscall.c       system call table
  console.c       reads a line from the UART
  uart.c, sbi.c, printf.c, string.c
include/syscall.h system call numbers and sysctl keys
lib/format.c      printf shared by the kernel and user programs
user/             init, the shell and the programs, with a small libc
tools/gantt.py    trace -> ASCII/HTML Gantt chart + metrics + equivalent OSTEP command
tools/run.sh      runs a demo in QEMU without interaction
demos/            the demo scripts
```

## OSTEP chapters and GlassOS components

Each OSTEP chapter, the part of GlassOS that implements it, and how to see it.
The **`[boot]` line** column names the line the component prints during boot,
which also shows the chapter number (see [Boot messages](docs/internals-block1.md#what-you-see-at-boot)).

### Implemented (block 1)

| Ch. | Topic | GlassOS component (files) | `[boot]` line | How to see it | OSTEP homework |
|---|---|---|---|---|---|
| 2 | Introduction | the `cpu` program: a virtualized CPU shared by many programs | | `cpu A 3 & cpu B 3 & cpu C 3`, demo `virtualization.txt` | |
| 4 | Processes | `struct proc` and states (`kernel/proc.h`), process table `procs[]` (`kernel/proc.c`) | `proc` | `ps`, `trace on` | `process-run.py` |
| 5 | Process API | `kfork`, `kexit`, `kwait` (`kernel/proc.c`), `kexec` (`kernel/exec.c`), the shell (`user/sh.c`) | `exec`, `proc` | `forkdemo`, any shell command | `fork.py` |
| 6 | Limited direct execution | `kernel/entry.S`, trap entry and exit (`kernel/kernelvec.S`, `kernel/trap.c`), system calls (`kernel/syscall.c`, `user/usys.S`), timer (`kernel/sbi.c`), context switch (`kernel/swtch.S`) | `sbi`, `kernel`, `trap`, `timer`, `sched` | `trace on` (RUN, PREEMPT events), `make qemu-gdb` | |
| 7 | Scheduling | policy interface (`kernel/sched.h`, `kernel/sched.c`), `sched_fifo.c`, `sched_sjf.c` (SJF, STCF), `sched_rr.c`; metrics in `tools/gantt.py` | `sched` | `sched fifo` / `sjf` / `stcf` / `rr`, demos `fifo-sjf.txt`, `rr.txt` | `scheduler.py` |
| 8 | MLFQ | `kernel/sched_mlfq.c` (the 5 rules, boost) | `sched` | `sched mlfq ...`, demo `mlfq.txt` | `mlfq.py` |
| 9 | Lottery | `kernel/sched_lottery.c` | `sched` | `sched lottery ...`, demo `lottery.txt` | `lottery.py` |
| 13 | Address spaces | user layout (`kernel/param.h`), `uvmcreate` (`kernel/vm.c`), loading segments and stack (`kernel/exec.c`) | `vm`, `proc` | the `pid 1 init` boot line | |
| 17 | Free-space management | page free list (`kernel/kalloc.c`), 4 KB pages only | `kalloc` | free pages in `ps` | |
| 18 | Paging | Sv39 page tables, `walk`, PTE bits (`kernel/vm.c`, `kernel/riscv.h`) | `vm` | `make qemu-gdb` | |
| 19 | TLB | only the flush: `sfence.vma` in `kvmuse` (`kernel/vm.c`) at every switch | | | |
| 20 | Smaller tables | 3-level tables, gigapages for the kernel (`kernel/vm.c`) | `vm` | | |
| 36 | I/O devices | 16550 UART, polled (`kernel/uart.c`), console (`kernel/console.c`) | `uart` | | |

### Planned (blocks 2-5)

| Ch. | Topic | Block | Planned component | OSTEP homework |
|---|---|---|---|---|
| 10 | Multiprocessor scheduling | 3 | more CPUs, per-CPU queues | `multi.py` |
| 14 | Memory API | 2 | `sbrk`, user `malloc` | |
| 15 | Address translation | 2 | base & bounds mode | `relocation.py` |
| 16 | Segmentation | 2 | segmentation mode (code, heap, stack) | `segmentation.py` |
| 17 | Free-space management | 2 | `malloc` with first, best and worst fit, coalescing | `malloc.py` |
| 18 | Paging | 2 | `vmmap`, translation events in the trace | `paging-linear-translate.py` |
| 19 | TLB | 2 | software-managed TLB with miss counters | `tlb.c` |
| 20 | Smaller tables | 2 | `ptstat`: linear vs multi-level table size | `paging-multilevel-translate.py` |
| 21-22 | Swapping | 2 | demand paging, swap, FIFO / LRU / clock / random | `mem.c`, `paging-policy.py` |
| 26-27 | Threads | 3 | `clone`, user threads, a shared counter without locks | `x86.py`, `threads-api` |
| 28 | Locks | 3 | test-and-set, ticket, yield and sleeping locks | `x86.py` |
| 29 | Lock-based data structures | 3 | exact and approximate counters, list, hash table | |
| 30 | Condition variables | 3 | `cv_wait` / `cv_signal`, producer/consumer | `threads-cv` |
| 31 | Semaphores | 3 | semaphores built on locks and CVs | `threads-sema` |
| 32 | Concurrency bugs | 3 | deadlock detector on the lock-order graph | `threads-bugs` |
| 36 | I/O devices | 4 | UART with interrupts, virtio-blk with DMA | |
| 37 | Hard disk drives | 4 | seek and rotation model, FIFO / SSTF / SCAN | `disk.py` |
| 38 | RAID | 4 | RAID 0 / 1 / 4 / 5, simulated disk failure | `raid.py` |
| 39 | Files and directories | 5 | `open`, `read`, `write`, `link`, `unlink`, file descriptors | |
| 40 | File system implementation | 5 | vsfs: superblock, bitmaps, inodes, `fsdump` | `vsfs.py` |
| 41 | FFS | 5 | cylinder-group allocation | `ffs.py` |
| 42 | Crash consistency | 5 | journaling, simulated crash, `fsck` | `fsck.py` |

## Next blocks

1. ~~Lectures 1-3: processes and scheduling~~
2. Lectures 4-9: emulated base & bounds, segmentation, free list, paging, software TLB, swapping
3. Lectures 10-15: multiple CPUs, locks, concurrent data structures, condition variables, semaphores, deadlock detector
4. Lectures 16-18: drivers, disk model and disk scheduling, RAID
5. Lectures 19-22: files and directories, vsfs, FFS, journaling and fsck
