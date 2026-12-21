// Lab "a new system call": the structure getprocinfo() fills in.
// Shared by the kernel and user programs, like syscall.h.
#ifndef GLASSOS_PROCINFO_H
#define GLASSOS_PROCINFO_H

// Process states: same values, in the same order, as enum procstate in kernel/proc.h.
#define PI_UNUSED    0
#define PI_USED      1
#define PI_HELD      2
#define PI_RUNNABLE  3
#define PI_RUNNING   4
#define PI_SLEEPING  5
#define PI_ZOMBIE    6

struct procinfo {
  int pid;
  int ppid;          // parent's pid; 0 if there is no parent (init)
  int state;         // PI_*
  char name[16];     // program name, terminated by 0
  long runtime;      // CPU ticks used
  int level;         // MLFQ level
  int tickets;       // lottery tickets
};

#endif
