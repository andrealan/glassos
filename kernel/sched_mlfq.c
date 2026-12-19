// Multi-Level Feedback Queue (OSTEP cap. 8). Le regole del libro:
//  1. Se Priorità(A) > Priorità(B), esegue A.
//  2. Se Priorità(A) = Priorità(B), A e B in round robin con il quanto.
//  3. Un job nuovo entra nella coda più alta (livello 0).
//  4. Quando un job ha consumato il suo allotment a un livello (anche
//     in più riprese, rinunciando alla CPU per l'I/O), scende di un livello.
//     Con stay=1 si usa la regola originale (4a/4b): chi rinuncia alla CPU
//     prima della fine dell'allotment lo ricomincia da capo. È aggirabile:
//     un job che fa I/O spesso resta per sempre in cima (OSTEP fig. 8.4-8.6).
//  5. Ogni "boost" tick, tutti i job tornano al livello 0.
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
  if (why == ENQ_ARRIVE) {          // regola 3
    p->level = 0;
    p->level_used = 0;
  }
  if (why == ENQ_WAKE && sp.stay)   // regola 4b originale
    p->level_used = 0;
  if (p->level >= sp.levels)
    p->level = sp.levels - 1;
  q_push(&mq[p->level], p);
}

static struct proc *pick(void)
{
  for (int l = 0; l < sp.levels; l++)   // regola 1
    if (mq[l].n > 0)
      return q_pop(&mq[l]);
  return 0;
}

static int tick(struct proc *cur)
{
  cur->slice_used++;
  cur->level_used++;
  // regola 4: allotment esaurito, scendi di livello
  if (cur->level_used >= sp.quantum * sp.allot && cur->level < sp.levels - 1) {
    cur->level++;
    cur->level_used = 0;
    trace("PRIO pid=%d level=%d", cur->pid, cur->level);
    return 1;
  }
  // regola 1: è arrivato qualcuno più importante
  for (int l = 0; l < cur->level; l++)
    if (mq[l].n > 0)
      return 1;
  // regola 2: quanto finito e qualcuno allo stesso livello aspetta
  if (cur->slice_used >= sp.quantum) {
    if (mq[cur->level].n > 0)
      return 1;
    cur->slice_used = 0;
  }
  return 0;
}

// regola 5: il boost
static void global_tick(void)
{
  // il boost si conta dall'inizio dell'esperimento, come nel simulatore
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
