// Page replacement policies (OSTEP ch. 22). Each one looks at the frame
// table and chooses the page to send to swap.
#include "defs.h"
#include "proc.h"
#include "swap.h"

// FIFO: the page loaded first.
static struct frame *fifo_pick(struct proc *p)
{
  (void)p;
  struct frame *v = 0;
  for (int i = 0; i < NFRAME; i++)
    if (frames[i].p && (!v || frames[i].loaded < v->loaded))
      v = &frames[i];
  return v;
}

// LRU: the page whose last reference is the oldest.
static struct frame *lru_pick(struct proc *p)
{
  (void)p;
  struct frame *v = 0;
  for (int i = 0; i < NFRAME; i++)
    if (frames[i].p && (!v || frames[i].lastref < v->lastref))
      v = &frames[i];
  return v;
}

// OPT (Belady): the page that will be used furthest in the future. Only the
// faulting process has told the kernel its future (SC_FUTURE, the "oracle",
// like SJF in block 1); pages of other processes count as never used again.
// Ties go to the page loaded last, as in paging-policy.py.
static struct frame *opt_pick(struct proc *p)
{
  struct frame *v = 0;
  int best = -1, done[NFRAME];
  memset(done, 0, sizeof(done));
  for (;;) {   // frames in load order
    struct frame *f = 0;
    for (int i = 0; i < NFRAME; i++)
      if (frames[i].p && !done[i] && (!f || frames[i].loaded < f->loaded))
        f = &frames[i];
    if (!f)
      break;
    done[f - frames] = 1;
    int when = NFUTURE + 1;   // never again
    if (f->p == p) {
      int page = (f->va - p->rg[RG_HEAP].start) / PGSIZE;
      for (int j = p->refs; j < p->nfuture; j++)
        if (p->future[j] == page) {
          when = j;
          break;
        }
    }
    if (when >= best) {
      best = when;
      v = f;
    }
  }
  return v;
}

// Clock: the hand goes round the frames; a page with the use bit set gets a
// second chance (the bit is cleared), the first one without it is the victim.
static int hand;
static struct frame *clock_pick(struct proc *p)
{
  (void)p;
  for (int n = 0; n < 2 * NFRAME + 1; n++) {
    struct frame *f = &frames[hand];
    hand = (hand + 1) % NFRAME;
    if (!f->p)
      continue;
    if (f->use)
      f->use = 0;
    else
      return f;
  }
  return 0;
}

// Random: any page, chosen with an xorshift generator ("vm seed=N").
static uint64 rstate = 1;
void repl_seed(uint64 s) { rstate = s ? s : 1; }
uint64 repl_rand(void)
{
  rstate ^= rstate << 13;
  rstate ^= rstate >> 7;
  rstate ^= rstate << 17;
  return rstate;
}

static struct frame *random_pick(struct proc *p)
{
  (void)p;
  int n = 0;
  for (int i = 0; i < NFRAME; i++)
    if (frames[i].p)
      n++;
  if (!n)
    return 0;
  int k = repl_rand() % n;
  for (int i = 0; i < NFRAME; i++)
    if (frames[i].p && k-- == 0)
      return &frames[i];
  return 0;
}

struct repl_policy fifo_repl = { "fifo", fifo_pick };
struct repl_policy lru_repl = { "lru", lru_pick, 1 };
struct repl_policy opt_repl = { "opt", opt_pick };
struct repl_policy clock_repl = { "clock", clock_pick };
struct repl_policy random_repl = { "random", random_pick };
