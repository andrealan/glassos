// SJF and STCF (OSTEP ch. 7.4-7.5): run the shortest job (or the one with
// the least work left). Job lengths are required: the shell declares them
// with sysctl(SC_HINT), our "oracle".
#include "defs.h"
#include "proc.h"
#include "sched.h"

static struct pqueue rq;

static long remaining(struct proc *p)
{
  if (p->hint <= 0)
    return 1L << 40;   // unknown length: goes last
  return p->hint - (long)p->runtime;
}

static void init(void) { q_init(&rq); }
static void enqueue(struct proc *p, int why) { (void)why; q_push(&rq, p); }

static struct proc *pick(void)
{
  struct proc *best = 0;
  for (struct proc *p = rq.head; p; p = p->qnext)
    if (!best || remaining(p) < remaining(best))
      best = p;   // ties go to the first in the queue
  if (best)
    q_remove(&rq, best);
  return best;
}

static int sjf_tick(struct proc *cur) { (void)cur; return 0; }

// STCF: if a queued job has less work left, it takes the CPU.
static int stcf_tick(struct proc *cur)
{
  for (struct proc *p = rq.head; p; p = p->qnext)
    if (remaining(p) < remaining(cur))
      return 1;
  return 0;
}

struct sched_policy sjf_policy = { "sjf", init, enqueue, pick, sjf_tick, 0 };
struct sched_policy stcf_policy = { "stcf", init, enqueue, pick, stcf_tick, 0 };
