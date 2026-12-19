// Interfaccia delle politiche di scheduling: ogni politica è un "plugin".
#ifndef GLASSOS_SCHED_H
#define GLASSOS_SCHED_H
#include "types.h"
struct proc;

// Perché un processo entra in coda.
enum enq_reason { ENQ_ARRIVE, ENQ_WAKE, ENQ_PREEMPT, ENQ_YIELD, ENQ_REQUEUE };

struct sched_policy {
  const char *name;
  void (*init)(void);                          // svuota le code
  void (*enqueue)(struct proc *p, int why);    // p diventa pronto
  struct proc *(*pick)(void);                  // sceglie e toglie dalla coda il prossimo
  int (*tick)(struct proc *cur);               // a ogni tick: 1 = togli la CPU a cur
  void (*global_tick)(void);                   // opzionale: a ogni tick (es. boost MLFQ)
};

struct schedparams {
  int quantum;   // tick per quanto
  int allot;     // MLFQ: quanti consumabili a un livello prima di scendere
  int boost;     // MLFQ: periodo del boost in tick (0 = mai)
  int levels;    // MLFQ: numero di code
  uint64 seed;   // lottery
  int stay;      // MLFQ: 1 = chi fa I/O conserva l'allotment (regola 4 originale)
};

extern uint64 batch_t0;   // tick di inizio dell'ultimo esperimento (BATCH)

extern struct sched_policy *policy;
extern struct schedparams sp;

// Coda FIFO semplice, collegata tramite proc->qnext.
struct pqueue {
  struct proc *head, *tail;
  int n;
};
void q_init(struct pqueue *q);
void q_push(struct pqueue *q, struct proc *p);
struct proc *q_pop(struct pqueue *q);
void q_remove(struct pqueue *q, struct proc *p);

#endif
