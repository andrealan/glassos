// Il processo (OSTEP cap. 4): stato, registri salvati, memoria, statistiche.
#ifndef GLASSOS_PROC_H
#define GLASSOS_PROC_H
#include "types.h"

// Registri salvati da swtch() durante il context switch (OSTEP cap. 6).
struct context {
  uint64 ra, sp;
  uint64 s0, s1, s2, s3, s4, s5, s6, s7, s8, s9, s10, s11;
};

// Registri utente salvati da uservec al momento della trap.
// L'ordine dei campi è usato da kernelvec.S: non cambiarlo.
struct trapframe {
  uint64 ra, sp, gp, tp, t0, t1, t2, s0, s1;          // 0..64
  uint64 a0, a1, a2, a3, a4, a5, a6, a7;              // 72..128
  uint64 s2, s3, s4, s5, s6, s7, s8, s9, s10, s11;    // 136..208
  uint64 t3, t4, t5, t6;                              // 216..240
  uint64 epc;                                         // 248
  uint64 kernel_sp;                                   // 256
};

// HELD: creato con fork() ma trattenuto dal "cancello" della shell,
// così tutti i job di un comando arrivano nello stesso tick.
enum procstate { UNUSED, USED, HELD, RUNNABLE, RUNNING, SLEEPING, ZOMBIE };

struct proc {
  enum procstate state;
  int pid;
  char name[16];
  struct proc *parent;
  void *chan;               // su cosa dorme (SLEEPING)
  uint64 wake_at;           // tick di risveglio per sleep()
  int xstate;               // codice di uscita

  pagetable_t pagetable;
  uint64 kstack_top;
  struct trapframe tf;
  struct context ctx;

  // Statistiche (in tick) per tempo di risposta e turnaround (OSTEP cap. 7)
  uint64 t_arrive, t_first, t_end, runtime;
  uint64 burst_end;         // runtime a cui finisce il burst di CPU dichiarato
  int ran;

  // Campi usati dalle politiche di scheduling
  struct proc *qnext;       // collegamento nella coda della politica
  int slice_used;           // tick usati del quanto corrente
  int level, level_used;    // MLFQ: coda e tempo consumato a quel livello
  int tickets;              // lottery
  long hint;                // SJF/STCF: durata dichiarata
};

struct cpu {
  struct proc *proc;        // processo in esecuzione (0 = scheduler)
  struct context ctx;       // contesto del ciclo dello scheduler
};

extern struct proc procs[NPROC];

#endif
