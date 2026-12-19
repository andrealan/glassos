// Round robin (OSTEP ch. 7.7): each job uses one quantum, then goes to the back of the queue.
#include "defs.h"
#include "proc.h"
#include "sched.h"

static struct pqueue rq;

static void init(void) { q_init(&rq); }
static void enqueue(struct proc *p, int why) { (void)why; q_push(&rq, p); }
static struct proc *pick(void) { return q_pop(&rq); }

static int tick(struct proc *cur)
{
  if (++cur->slice_used >= sp.quantum) {
    if (rq.n > 0)
      return 1;
    cur->slice_used = 0;   // nobody else is waiting: start a new quantum
  }
  return 0;
}

struct sched_policy rr_policy = { "rr", init, enqueue, pick, tick, 0 };
