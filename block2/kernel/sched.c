// Shared infrastructure for the scheduling policies, and the "knobs" (sysctl).
#include "defs.h"
#include "proc.h"
#include "sched.h"
#include "../include/syscall.h"

extern struct sched_policy fifo_policy, sjf_policy, stcf_policy,
    rr_policy, mlfq_policy, lottery_policy;

static struct sched_policy *policies[SP_COUNT] = {
  [SP_FIFO] &fifo_policy,  [SP_SJF] &sjf_policy,   [SP_STCF] &stcf_policy,
  [SP_RR] &rr_policy,      [SP_MLFQ] &mlfq_policy, [SP_LOTTERY] &lottery_policy,
};

struct sched_policy *policy;
struct schedparams sp = { .quantum = 1, .allot = 1, .boost = 0, .levels = 3, .seed = 1, .stay = 0 };
uint64 batch_t0;

void q_init(struct pqueue *q)
{
  q->head = q->tail = 0;
  q->n = 0;
}

void q_push(struct pqueue *q, struct proc *p)
{
  p->qnext = 0;
  if (q->tail)
    q->tail->qnext = p;
  else
    q->head = p;
  q->tail = p;
  q->n++;
}

struct proc *q_pop(struct pqueue *q)
{
  struct proc *p = q->head;
  if (!p)
    return 0;
  q->head = p->qnext;
  if (!q->head)
    q->tail = 0;
  q->n--;
  p->qnext = 0;
  return p;
}

void q_remove(struct pqueue *q, struct proc *p)
{
  struct proc *prev = 0;
  for (struct proc *c = q->head; c; prev = c, c = c->qnext) {
    if (c != p)
      continue;
    if (prev)
      prev->qnext = c->qnext;
    else
      q->head = c->qnext;
    if (q->tail == c)
      q->tail = prev;
    q->n--;
    c->qnext = 0;
    return;
  }
}

static void trace_policy(void)
{
  trace("POLICY name=%s q=%d allot=%d boost=%d levels=%d stay=%d seed=%lu",
        policy->name, sp.quantum, sp.allot, sp.boost, sp.levels, sp.stay, sp.seed);
}

void sched_init(void)
{
  policy = &rr_policy;
  policy->init();
  char names[64];
  int n = 0;
  for (int i = 0; i < SP_COUNT; i++) {   // "fifo sjf stcf rr mlfq lottery"
    const char *s = policies[i]->name;
    while (*s)
      names[n++] = *s++;
    if (i < SP_COUNT - 1)
      names[n++] = ' ';
  }
  names[n] = 0;
  bootlog("sched", "ch. 7-9", "policy %s q=%d; plugins: %s", policy->name, sp.quantum, names);
}

// Switch policy on the fly: the queues are rebuilt from the ready processes.
static void sched_set(int which)
{
  policy = policies[which];
  policy->init();
  for (int pid = 0;;) {   // re-queue in pid order
    struct proc *best = 0;
    for (struct proc *p = procs; p < &procs[NPROC]; p++)
      if (p->state == RUNNABLE && p->pid > pid && (!best || p->pid < best->pid))
        best = p;
    if (!best)
      break;
    policy->enqueue(best, ENQ_REQUEUE);
    pid = best->pid;
  }
  trace_policy();
}

long sched_ctl(int key, long a, long b)
{
  struct proc *p;
  switch (key) {
  case SC_POLICY:
    if (a < 0 || a >= SP_COUNT)
      return -1;
    sched_set(a);
    return 0;
  case SC_QUANTUM:
    if (a < 1) return -1;
    sp.quantum = a;
    return 0;
  case SC_ALLOT:
    if (a < 1) return -1;
    sp.allot = a;
    return 0;
  case SC_BOOST:
    if (a < 0) return -1;
    sp.boost = a;
    return 0;
  case SC_LEVELS:
    if (a < 1 || a > MAXLEVELS) return -1;
    sp.levels = a;
    return 0;
  case SC_STAY:
    sp.stay = a != 0;
    return 0;
  case SC_SEED:
    sp.seed = a;
    return 0;
  case SC_TRACE:
    trace_enabled = a != 0;
    trace_policy();
    swaptracepolicy();
    return 0;
  case SC_GATE:
    if (a)
      gate_closed = 1;
    else
      release_pending = 1;   // released by clockintr() on the next tick
    return 0;
  case SC_HINT:
    if (!(p = findproc(a)))
      return -1;
    p->hint = b;
    return 0;
  case SC_TICKETS:
    if (!(p = findproc(a)) || b < 1)
      return -1;
    p->tickets = b;
    return 0;
  case SC_BURST:
    p = myproc();
    p->burst_end = p->runtime + (a > 0 ? a : 0);
    return p->burst_end;
  case SC_SHOW:
    kprintf("policy: %s  quantum=%d", policy->name, sp.quantum);
    if (policy == &mlfq_policy)
      kprintf("  levels=%d allot=%d boost=%d stay=%d", sp.levels, sp.allot, sp.boost, sp.stay);
    if (policy == &lottery_policy)
      kprintf("  seed=%lu", sp.seed);
    kprintf("  (1 tick = %d ms)\n", 1000 / TICK_HZ);
    return 0;
  }
  return vmctl(key, a, b);   // the memory keys (kernel/vmspace.c)
}
