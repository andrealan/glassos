// Scheduling policy interface: each policy is a "plugin".
#ifndef GLASSOS_SCHED_H
#define GLASSOS_SCHED_H
#include "types.h"
struct proc;

// Why a process is being queued.
enum enq_reason { ENQ_ARRIVE, ENQ_WAKE, ENQ_PREEMPT, ENQ_YIELD, ENQ_REQUEUE };

struct sched_policy {
  const char *name;
  void (*init)(void);                          // empty the queues
  void (*enqueue)(struct proc *p, int why);    // p becomes ready
  struct proc *(*pick)(void);                  // choose the next one and remove it from the queue
  int (*tick)(struct proc *cur);               // on every tick: 1 = take the CPU away from cur
  void (*global_tick)(void);                   // optional: on every tick (e.g. MLFQ boost)
};

struct schedparams {
  int quantum;   // ticks per quantum
  int allot;     // MLFQ: quanta a job may use at a level before moving down
  int boost;     // MLFQ: boost period in ticks (0 = never)
  int levels;    // MLFQ: number of queues
  uint64 seed;   // lottery
  int stay;      // MLFQ: 1 = a job doing I/O keeps its allotment (original rule 4)
};

extern uint64 batch_t0;   // start tick of the latest experiment (BATCH)

extern struct sched_policy *policy;
extern struct schedparams sp;

// Simple FIFO queue, linked through proc->qnext.
struct pqueue {
  struct proc *head, *tail;
  int n;
};
void q_init(struct pqueue *q);
void q_push(struct pqueue *q, struct proc *p);
struct proc *q_pop(struct pqueue *q);
void q_remove(struct pqueue *q, struct proc *p);

#endif
