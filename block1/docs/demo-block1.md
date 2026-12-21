*English | [Italiano](demo-block1.it.md)*

# Block 1 demo: presenter's guide

> All commands are run from the `block1` folder of the repository.

A demo of about 15 minutes on the concepts of lessons 1-3 (OSTEP chapters 2, 4-9).
It has two parts:

- **Part A, live (5 minutes):** you type commands in the GlassOS shell.
- **Part B, with Gantt charts (10 minutes):** you project the HTML page
  produced by the script `demos/block1-tour.txt` and discuss one experiment at a time.

The idea behind the whole demo: **before showing a result, ask the audience
to predict it**. The correct numbers are written below.

## Preparation (before the lesson)

From the `glassos` folder (the same commands work on Mac and Linux):

```bash
git pull
```

```bash
make demo D=demos/block1-tour.txt
```

The command runs the whole tour without interaction and creates:

- `out/block1-tour.html`: the Gantt charts to project in part B. Open it in the browser and keep it ready in a tab;
- `out/block1-tour.log`: the full output.

Also open a terminal with a large font for part A.

## Part A: live

Start GlassOS:

```bash
make qemu
```

**1. Boot and privilege levels (ch. 6).**
Before the prompt, many lines appear: "Domain0", "Boot HART"…

> *What to say:* "This is not our operating system yet: it is OpenSBI, the
> firmware running in Machine mode. It then hands control to the kernel in
> Supervisor mode, and the kernel starts programs in User mode. These are the
> three privilege levels of RISC-V."

Then come GlassOS's own `[boot]` lines, one per component, each with its OSTEP
chapter.

> *What to say:* "Every line is a piece of the kernel starting up, and next to
> it the chapter of the book it implements: memory (17-20), processes (4),
> scheduler (7-9), traps and timer (6). The last one says that from now on the
> kernel lives in the scheduler loop."

**2. Processes (ch. 4).**

```text
ps
```

> *Question:* "The system has just started and we haven't launched anything:
> how many processes are there?"
> *Answer:* two. `init` (pid 1) is blocked in `wait`, the shell `sh` (pid 2) is running.

**3. The virtualized CPU (ch. 2).**

```text
cpu A 3 & cpu B 3 & cpu C 3
```

The letters come out interleaved: A, B, C, A, B, C…

> *What to say:* "There is only one CPU, but each of the three programs believes
> it has the whole CPU to itself. The timer interrupts the program every 10 ms
> and the kernel hands the CPU to the next one. This is exactly the example
> from chapter 2."

**4. fork and wait (ch. 5).**

```text
forkdemo
```

> *Question:* "Who prints last, the parent or the child?"
> *Answer:* always the parent, because it calls `wait()` and waits for the child to finish.

**5. A trace line (optional, 30 seconds).**

```text
trace on
job 3
trace off
```

> *What to say:* "Every line starting with `@` is a kernel decision: who
> arrives, who runs, who exits. From these lines we rebuild the charts we are
> about to see."

Finish with `halt` and switch to the HTML page.

## Part B: the Gantt charts

Each experiment on the `out/block1-tour.html` page matches one step of the
script. Read the command, ask the question, then scroll to the chart.
Time units are ticks: 1 tick = 10 ms.

### Experiment 1: FIFO and the convoy effect (ch. 7)

`sched fifo`, then `job 30 & job 5 & job 5`.

> *Question:* "The long job arrives first. How long do the two short jobs wait?"
> *Answer:* 30 and 35 ticks: they wait for the whole long job, like cars stuck
> behind a truck. Average turnaround **35.00**, average response **21.67**.

### Experiment 2: SJF (ch. 7)

`sched sjf`, same jobs.

> *Question:* "What changes if we run the short jobs first?"
> *Answer:* average turnaround drops from 35.00 to **18.33**. The long job
> still finishes at 40, but the short ones finish at 5 and 10.
> *Note:* SJF must know how long the jobs are. Here the shell tells it
> (the "oracle"), while a real system cannot know.

### Experiment 3: round robin (ch. 7)

`sched rr q=1`, then `job 20 & job 20 & job 20`.

> *Question:* "Three identical jobs, quantum of 1 tick: what is the response time like? And turnaround?"
> *Answer:* average response **1.00** (excellent: everyone starts right away),
> average turnaround **59.00** (terrible: everyone finishes at the end). With SJF
> the same three jobs would give a turnaround of 40.00. This is the trade-off
> between the two metrics.

### Experiment 4: MLFQ (ch. 8)

`sched mlfq levels=3 q=2 allot=2 stay=1`, then `job 30 & iojob 1 3 10`.

In the ASCII chart the digits 0, 1, 2 show at which level the job was
running; on the HTML page the levels have different colors.

> *Question:* "The scheduler doesn't know which job is interactive. How does it find out?"
> *Answer:* from its behavior. The long job uses up its whole allotment and
> moves down 0 → 1 → 2. The job doing I/O uses 1 tick at a time and always
> stays at level 0: when it wakes up it jumps straight to the front.

### Experiment 5: starvation (ch. 8)

Same configuration, `job 20 & iojob 2 1 30 & iojob 2 1 30`.

> *Question:* "What happens to the long job when there are two interactive jobs?"
> *Answer:* it sits idle for **120 ticks**: it finishes at 140, after the other
> two have finished (at 122 and 124). The interactive jobs take turns at
> level 0 and never leave the CPU free.

### Experiment 6: the boost (ch. 8, rule 5)

Same workload, but with `boost=20`.

> *Question:* "How can we prevent starvation?"
> *Answer:* every 20 ticks all jobs go back to level 0. The long job gets
> the CPU at regular intervals and finishes at **90** instead of 140.

### Experiment 7: lottery (ch. 9)

`sched lottery q=1 seed=42`, then `t=300 job 40 & t=100 job 40`.

> *Question:* "Two identical jobs, one with three times the tickets. What share of the CPU does it get?"
> *Answer:* about 75% while both are running. It finishes at **55**,
> the other at 80. Unfairness is U = 55/80 = **0.69**.
> *Note:* this is an average. Changing the seed (`seed=`) changes the draws.
> With longer jobs the unfairness gets closer to 1 (demo `lottery.txt`).

## Wrap-up (1 minute)

> *What to say:* "Every number you have seen comes from a real kernel running
> on an emulated RISC-V processor, not from a model. And it matches the OSTEP
> homework simulators: under each chart there is the command to check it."

For those who want to dig deeper: the README explains the code, and the
[internals handout](internals-block1.md) explains how everything works inside, section by section, in OSTEP's order.
The suggested reading order starts from `kernel/proc.h` and `kernel/trap.c`.

## If something goes wrong

| Problem | Solution |
|---|---|
| QEMU doesn't respond | Ctrl-A then x quits QEMU |
| A long job blocks the shell | wait for it to finish, or Ctrl-A x and restart with `make qemu` |
| The HTML page is missing | rerun `make demo D=demos/block1-tour.txt` |
| Numbers differ from this guide | check that you have the latest version with `git pull` |
