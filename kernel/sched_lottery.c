// Lottery scheduling (OSTEP cap. 9): a ogni quanto si estrae un biglietto;
// vince il processo che lo possiede. Più biglietti = più CPU, in media.
#include "defs.h"
#include "proc.h"
#include "sched.h"

static struct pqueue rq;
static uint64 rng;

static uint64 rnd(void)   // xorshift64
{
  rng ^= rng << 13;
  rng ^= rng >> 7;
  rng ^= rng << 17;
  return rng;
}

static void init(void)
{
  q_init(&rq);
  rng = sp.seed * 0x9E3779B97F4A7C15UL | 1;
}

static void enqueue(struct proc *p, int why) { (void)why; q_push(&rq, p); }

static struct proc *pick(void)
{
  if (rq.n == 0)
    return 0;
  uint64 total = 0;
  for (struct proc *p = rq.head; p; p = p->qnext)
    total += p->tickets;
  uint64 winner = rnd() % total;
  uint64 counter = 0;
  for (struct proc *p = rq.head; p; p = p->qnext) {
    counter += p->tickets;
    if (counter > winner) {
      trace("LOTTERY pid=%d winner=%lu total=%lu", p->pid, winner, total);
      q_remove(&rq, p);
      return p;
    }
  }
  panic("lottery");
}

static int tick(struct proc *cur)
{
  if (++cur->slice_used >= sp.quantum) {
    if (rq.n > 0)
      return 1;
    cur->slice_used = 0;
  }
  return 0;
}

struct sched_policy lottery_policy = { "lottery", init, enqueue, pick, tick, 0 };
