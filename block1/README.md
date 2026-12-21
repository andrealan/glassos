# GlassOS, block 1: processes and scheduling

*English | [Italiano](README.it.md)*

Block 1 of [GlassOS](../README.md) (lectures 1-3, OSTEP chapters 4-9):
processes, `fork/exec/wait`, traps, the timer, context switches and five
scheduling policies that can be swapped while the system is running.

This folder is self-contained: run every command from here (`cd block1`).
Installation and the other blocks are described in the
[main README](../README.md).

- [Usage](#usage)
- [Comparison with the OSTEP simulators](#comparison-with-the-ostep-simulators)
- [How block 1 works](#how-block-1-works)
- [File map](#file-map)
- [OSTEP chapters and GlassOS components](#ostep-chapters-and-glassos-components)
- [Internals handout](docs/internals-block1.md): how block 1 works inside, following OSTEP's order: boot, processes, limited direct execution, scheduling, memory, system calls and the UART; each section with review questions and answers, plus file map, data structures and glossary
- [Lab: a new system call](docs/lab-syscall.md): `getppid`, `getprocinfo` and the cost of a system call, checked by the `systest` program

## Usage

From the `block1` folder:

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
| `lab-syscall.txt` | 3 | Runs `systest`, the checker of the [system call lab](docs/lab-syscall.md) |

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
In short:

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

- **Boot.** OpenSBI jumps to the kernel at `0x80200000`; `main()` initializes
  the components one by one, each printing a `[boot]` line with its OSTEP
  chapter, then creates `init`, which starts the shell.
- **Processes** (ch. 4-5). A process is a `struct proc` in a table of 32;
  `fork`, `exec`, `exit` and `wait` work as in Unix, and the shell is built on them.
- **Limited direct execution** (ch. 6). Programs run in U-mode directly on the
  CPU; system calls, the 100 Hz timer and errors bring the CPU back to the
  kernel through a trap, and `swtch` switches processes.
- **Scheduling** (ch. 7-9). The policy is a plugin with five functions; FIFO,
  SJF, STCF, RR, MLFQ and lottery can be swapped while the system runs.
- **Observing.** With `trace on` every kernel decision prints a line;
  `tools/gantt.py` turns the trace into a Gantt chart and the chapter 7 metrics.
- **Memory** (ch. 13, 17-20) is minimal for now: a free list of pages and one
  Sv39 page table per process. Block 2 will expand it.

All the details, with the code, real addresses, diagrams and review questions,
are in the [internals handout](docs/internals-block1.md):
[boot](docs/internals-block1.md#2-boot) ·
[processes](docs/internals-block1.md#3-processes-ch-4-5) ·
[limited direct execution](docs/internals-block1.md#4-limited-direct-execution-ch-6) ·
[scheduling](docs/internals-block1.md#5-scheduling-ch-7-9) ·
[memory](docs/internals-block1.md#6-memory-ch-13-17-20) ·
[system calls and UART](docs/internals-block1.md#7-system-calls-interrupts-and-the-uart-ch-6-36).

**Suggested reading order of the code:** `kernel/proc.h` → `user/sh.c`
(function `runline`) → `kernel/trap.c` → `kernel/kernelvec.S` and
`kernel/swtch.S` → `scheduler()` in `kernel/proc.c` → `kernel/sched_rr.c` →
`kernel/sched_mlfq.c`.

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
include/procinfo.h the structure of the lab's getprocinfo()
lib/format.c      printf shared by the kernel and user programs
user/             init, the shell and the programs, with a small libc
tools/gantt.py    trace -> ASCII/HTML Gantt chart + metrics + equivalent OSTEP command
tools/run.sh      runs a demo in QEMU without interaction
demos/            the demo scripts
```

## OSTEP chapters and GlassOS components

Each OSTEP chapter, the part of GlassOS that implements it, and how to see it.
The **`[boot]` line** column names the line the component prints during boot,
which also shows the chapter number (see [Boot messages](docs/internals-block1.md#24-what-you-see-at-boot)).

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

The chapters of the other blocks are listed in the [main README](../README.md#ostep-chapters-and-blocks).
