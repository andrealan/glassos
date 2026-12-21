*English | [Italiano](lab-syscall.it.md)*

# Lab: a new system call

> All commands are run from the `block1` folder of the repository.

**OSTEP chapter:** 6 (limited direct execution).
**Prerequisites:** handout, §4.5 (a system call's journey), §6.8 (`copyin` and
`copyout`) and §7.1-7.2 (the system calls and how to add one).
**Time:** about 2 hours.

You will add two system calls to GlassOS and a program that uses them, then
measure how much a system call costs. Along the way you will touch every part
of a trap's journey: the assembly stub that executes `ecall`, the number in
`a7`, the `switch` in the kernel, the return value in `a0`, and safely copying
data from the kernel to user space.

## How to check your work

The `systest` program is already in the system and checks exercises 1 and 2:

```bash
make demo D=demos/lab-syscall.txt
```

or the `systest` command in the shell of `make qemu`. Before you start it
prints `not implemented` for both exercises; at the end it must print
`systest: 21 OK, 0 FAIL`.

If the kernel panics (`*** PANIC`), QEMU stays stuck: in `make qemu` exit
with Ctrl-A then x; `make demo` stops by itself after 5 minutes.

## Exercise 1: `getppid()`

```c
int getppid(void);   // the parent's pid; 0 if there is no parent
```

Use number **15**. You need four changes, one per file:

1. `include/syscall.h`: the number (`SYS_getppid`) and `SYS_COUNT`;
2. `user/usys.S`: the stub that executes `ecall`;
3. `user/user.h`: the prototype, so programs can call it;
4. `kernel/syscall.c`: the `case` that computes the result.

Hint: look at how `getpid` is done; the parent is in `p->parent`.

**Check:** the `[boot] trap` line must say 15 calls, and `systest` must print
three OKs for exercise 1. One of the tests creates an "orphan": a process
whose parent exits before it does. Which pid must `getppid()` return to the
orphan, and why? (handout, §3.4)

## Exercise 2: `getprocinfo(pid, &info)`

```c
#include "../include/procinfo.h"
int getprocinfo(int pid, struct procinfo *pi);   // 0, or -1 on error
```

Use number **16**. The call fills the user's `struct procinfo` with the
information about process `pid`: pid, parent's pid, state, name, CPU used,
MLFQ level and tickets. The structure and the `PI_*` constants are already in
`include/procinfo.h`, shared by the kernel and the programs.

It must return -1 if:
- there is no process with that pid (watch out for `UNUSED` slots);
- the pointer `pi` is not user memory that can be written.

This is the important part of the exercise. The kernel receives a virtual
address from the program, and the program can pass anything: 0, a kernel
address, its own code. `systest` tries exactly these three cases. Reread
§6.8 of the handout and ask yourself:

- what happens if the kernel writes directly to address `pi`? (Try it: the
  result is instructive. Why does it panic even with a *correct* pointer?)
- which kernel function checks that the address is a writable user page?

Two details to get right:
- the arguments arrive in `tf->a0` and `tf->a1`;
- `struct procinfo` contains padding bytes: if you do not clear it before
  copying it, what ends up in user space?

**Check:** `systest` must print 19 OKs for exercise 2, and the line "the
kernel survived the bad pointers".

## Exercise 3: the `pinfo` program

Write `user/pinfo.c`, which uses `getprocinfo`:

- `pinfo` with no arguments prints itself and then all its ancestors, up to `init`;
- `pinfo PID ...` prints the given processes, or an error if they do not exist.

To add a program to the system, put its name in the `UPROGS` variable of the
`Makefile`: programs are embedded in the kernel image (there is no file
system yet), and the `[boot] exec` line will show one more program. A
possible result:

```
glass$ pinfo
PID  PPID  STATE    NAME        CPU(ticks) LEVEL  TICKETS
8    2     run      pinfo       0          0      100
2    1     blocked  sh          0          0      100
1    0     blocked  init        0          0      100
```

Question: `ps` already does something similar, but prints from the kernel.
What is the difference between a call that prints (`ps`) and one that returns
the data (`getprocinfo`)? Which one is more useful to a program?

## Exercise 4: how much a system call costs

This is the chapter 6 homework of OSTEP. Run:

```
glass$ systest bench
```

which calls `getpid()` 200,000 times and an empty function 20 million times,
and prints the time per call. Answer:

1. How many times more does a system call cost than a function call? Using
   §4.5, list the extra work the system call does.
2. Time is measured in 10 ms ticks: why does the program repeat the call so
   many times? What would happen with 100 calls?
3. QEMU emulates the CPU instruction by instruction. Is the ratio between the
   two times more reliable than the absolute times? Why?

## Going further

- Why not add everything to `sysctl`, which already takes a key and two
  arguments? Compare with `ioctl` in Unix.
- A `kill(pid)` call: what must the kernel do if the process to terminate is
  `SLEEPING`? And if it is `HELD`?
- What happens if the struct passed to `getprocinfo` straddles two pages, and
  the second one is not mapped? Read `copyto` in `kernel/vm.c`.

## The solution

The solution is not in this repository: ask your instructor.
