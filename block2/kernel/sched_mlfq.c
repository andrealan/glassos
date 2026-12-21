// Multi-Level Feedback Queue (OSTEP ch. 8). The book's rules:
//  1. If Priority(A) > Priority(B), A runs.
//  2. If Priority(A) = Priority(B), A and B run in round robin with the quantum.
//  3. A new job enters the highest queue (level 0).
//  4. Once a job has used up its allotment at a level (even across several
//     turns, giving up the CPU for I/O), it moves down one level.
//     With stay=1 the original rule (4a/4b) applies: a job that gives up the
//     CPU before its allotment ends starts it over. This can be gamed: a job
//     that does I/O often stays at the top forever (OSTEP fig. 8.4-8.6).
//  5. Every "boost" ticks, all jobs move back to level 0.
#include "defs.h"
#include "proc.h"
#include "sched.h"

static struct pqueue mq[MAXLEVELS];

static void init(void)
{
  for (int i = 0; i < MAXLEVELS; i++)
    q_init(&mq[i]);
  for (struct proc *p = procs; p < &procs[NPROC]; p++) {
    p->level = 0;
    p->level_used = 0;
  }
}

static void enqueue(struct proc *p, int why)
{
  if (why == ENQ_ARRIVE) {          // rule 3
    p->level = 0;
    p->level_used = 0;
  }
  if (why == ENQ_WAKE && sp.stay)   // original rule 4b
    p->level_used = 0;
  if (p->level >= sp.levels)
    p->level = sp.levels - 1;
  q_push(&mq[p->level], p);
}

static struct proc *pick(void)
{
  for (int l = 0; l < sp.levels; l++)   // rule 1
    if (mq[l].n > 0)
      return q_pop(&mq[l]);
  return 0;
}

static int tick(struct proc *cur)
{
  cur->slice_used++;
  cur->level_used++;
  // rule 4: allotment used up, move down a level
  if (cur->level_used >= sp.quantum * sp.allot && cur->level < sp.levels - 1) {
    cur->level++;
    cur->level_used = 0;
    trace("PRIO pid=%d level=%d", cur->pid, cur->level);
    return 1;
  }
  // rule 1: a higher-priority job is waiting
  for (int l = 0; l < cur->level; l++)
    if (mq[l].n > 0)
      return 1;
  // rule 2: quantum over and someone at the same level is waiting
  if (cur->slice_used >= sp.quantum) {
    if (mq[cur->level].n > 0)
      return 1;
    cur->slice_used = 0;
  }
  return 0;
}

// rule 5: the boost
static void global_tick(void)
{
  // the boost is counted from the start of the experiment, as in the simulator
  if (sp.boost <= 0 || ticks == batch_t0 || (ticks - batch_t0) % sp.boost != 0)
    return;
  for (int l = 1; l < sp.levels; l++) {
    struct proc *p;
    while ((p = q_pop(&mq[l])))
      q_push(&mq[0], p);
  }
  for (struct proc *p = procs; p < &procs[NPROC]; p++) {
    p->level = 0;
    p->level_used = 0;
  }
  trace("BOOST");
}

struct sched_policy mlfq_policy = { "mlfq", init, enqueue, pick, tick, global_tick };
