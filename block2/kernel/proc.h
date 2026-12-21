// The process (OSTEP ch. 4): state, saved registers, memory, statistics.
#ifndef GLASSOS_PROC_H
#define GLASSOS_PROC_H
#include "types.h"
#include "seg.h"

// Registers saved by swtch() during a context switch (OSTEP ch. 6).
struct context {
  uint64 ra, sp;
  uint64 s0, s1, s2, s3, s4, s5, s6, s7, s8, s9, s10, s11;
};

// User registers saved by uservec when a trap happens.
// kernelvec.S depends on the field order: do not change it.
struct trapframe {
  uint64 ra, sp, gp, tp, t0, t1, t2, s0, s1;          // 0..64
  uint64 a0, a1, a2, a3, a4, a5, a6, a7;              // 72..128
  uint64 s2, s3, s4, s5, s6, s7, s8, s9, s10, s11;    // 136..208
  uint64 t3, t4, t5, t6;                              // 216..240
  uint64 epc;                                         // 248
  uint64 kernel_sp;                                   // 256
};

// HELD: created by fork() but held back by the shell's "gate",
// so that all the jobs of one command arrive in the same tick.
enum procstate { UNUSED, USED, HELD, RUNNABLE, RUNNING, SLEEPING, ZOMBIE };

// The regions of the address space (OSTEP ch. 13 and 16): the parts of
// [USER_BASE, USER_TOP) the program may use, with their permissions.
// An access outside every region is a "segmentation fault".
enum { RG_CODE, RG_RODATA, RG_DATA, RG_HEAP, RG_GUARD, RG_STACK, NREGION };
struct region {
  uint64 start, end;        // [start, end); empty if start == end
  int perm;                 // PTE_R, PTE_W, PTE_X
};

struct proc {
  enum procstate state;
  int pid;
  char name[16];
  struct proc *parent;
  void *chan;               // what it is sleeping on (SLEEPING)
  uint64 wake_at;           // wake-up tick for sleep()
  int xstate;               // exit status

  pagetable_t pagetable;
  struct region rg[NREGION]; // the heap ends at rg[RG_HEAP].end, the "break"
  int nfaults;              // page faults resolved by allocating a page
  struct segtab segs;       // base and bounds or segments: kernel/seg.c
  // Swap (kernel/swap.c): the page in use, references, the OPT "oracle"
  uint64 hot;               // the only managed heap page valid right now
  uint64 refs, hits, misses;
  uint64 lastva;            // the heap page referenced last (swap counts each change once)
  uint64 tlbhits, tlbmisses; // TLB model: kernel/tlb.c
  int future[NFUTURE], nfuture;
  uint64 kstack_top;
  struct trapframe tf;
  struct context ctx;

  // Statistics (in ticks) for response time and turnaround (OSTEP ch. 7)
  uint64 t_arrive, t_first, t_end, runtime;
  uint64 burst_end;         // runtime at which the declared CPU burst ends
  int ran;

  // Fields used by the scheduling policies
  struct proc *qnext;       // link in the policy's queue
  int slice_used;           // ticks used of the current quantum
  int level, level_used;    // MLFQ: queue and time used at that level
  int tickets;              // lottery
  long hint;                // SJF/STCF: declared length
};

struct cpu {
  struct proc *proc;        // running process (0 = scheduler)
  struct context ctx;       // context of the scheduler loop
};

extern struct proc procs[NPROC];

#endif
