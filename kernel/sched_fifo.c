// FIFO (OSTEP cap. 7.3): chi arriva prima viene servito, senza mai interromperlo.
#include "defs.h"
#include "proc.h"
#include "sched.h"

static struct pqueue rq;

static void init(void) { q_init(&rq); }
static void enqueue(struct proc *p, int why) { (void)why; q_push(&rq, p); }
static struct proc *pick(void) { return q_pop(&rq); }
static int tick(struct proc *cur) { (void)cur; return 0; }

struct sched_policy fifo_policy = { "fifo", init, enqueue, pick, tick, 0 };
