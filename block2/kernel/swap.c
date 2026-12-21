// Swapping (OSTEP ch. 21-22): heap pages beyond the physical frames
// available go to a swap device, and come back on a page fault.
//
// "vm frames=N" gives the heap pages of all processes N physical frames.
// When a page is needed and all N are taken, the replacement policy
// (kernel/replace.c) chooses a victim: its content goes to the swap device
// (page-out) and its frame is reused. A page in swap comes back at the next
// access (page-in).
//
// Seeing every reference. Policies such as LRU need to know when each page
// is used, but the hardware only tells us when translation fails. So for the
// pages handled here, only one page per process is valid in the page table:
// the "hot" one. Touching any other resident page faults, the kernel records
// the reference and moves the hot page. It costs one trap each time the
// program moves to a different page, and gives the exact reference stream
// that paging-policy.py works on.
//
// The swap device is 4 MB of RAM set aside at boot. Real disks are slow:
// "vm disk=T" makes each page-in or page-out cost T ticks, during which the
// process is blocked and another one can run.
#include "defs.h"
#include "riscv.h"
#include "proc.h"
#include "swap.h"
#include "../include/syscall.h"

struct frame frames[NFRAME];
uint64 refclock;
int mem_frames;          // 0: no limit, the heap is not managed by swap
int mem_disk;            // ticks per page-in or page-out

static struct repl_policy *policies[] = {
  &fifo_repl, &lru_repl, &opt_repl, &clock_repl, &random_repl,
};
#define NREPL ((int)(sizeof(policies) / sizeof(policies[0])))
static struct repl_policy *repl = &fifo_repl;

static char *swapslot[NSWAP];      // the "disk": one page of RAM per slot
static char slotused[NSWAP];
static int nslotused;

static struct {
  uint64 refs, hits, misses, pageins, pageouts;
} st;

void swapinit(void)
{
  for (int i = 0; i < NSWAP; i++)
    if (!(swapslot[i] = kalloc()))
      panic("swapinit");
  char names[64];
  int n = 0;
  for (int i = 0; i < NREPL; i++) {
    for (const char *s = policies[i]->name; *s; s++)
      names[n++] = *s;
    names[n++] = i < NREPL - 1 ? ' ' : 0;
  }
  bootlog("swap", "ch. 21-22", "swap device: %d slots of 4 KB (%d MB) in RAM; policies: %s",
          NSWAP, NSWAP / 256, names);
}

static int allocslot(void)
{
  for (int i = 0; i < NSWAP; i++)
    if (!slotused[i]) {
      slotused[i] = 1;
      nslotused++;
      return i;
    }
  return -1;
}

void swapfreeslot(uint64 slot)
{
  if (slot < NSWAP && slotused[slot]) {
    slotused[slot] = 0;
    nslotused--;
  }
}

static int pageno(struct proc *p, uint64 va)
{
  return (va - p->rg[RG_HEAP].start) / PGSIZE;
}

static int framesused(void)
{
  int n = 0;
  for (int i = 0; i < NFRAME; i++)
    if (frames[i].p)
      n++;
  return n;
}

static struct frame *findframe(struct proc *p, uint64 va)
{
  for (int i = 0; i < NFRAME; i++)
    if (frames[i].p == p && frames[i].va == va)
      return &frames[i];
  return 0;
}

// Sleep for the time the "disk" takes.
static void diskwait(struct proc *p, int ops)
{
  if (!mem_disk || !ops)
    return;
  p->wake_at = ticks + (uint64)ops * mem_disk;
  while (ticks < p->wake_at)
    sleep(&ticks, "swap");
}

// The hot page of p stops being valid: the next access to it will fault.
static void cool(struct proc *p)
{
  if (!p->hot)
    return;
  pte_t *pte = walk(p->pagetable, p->hot, 0);
  if (pte && (*pte & PTE_V) && (*pte & PTE_TRK))
    *pte &= ~PTE_V;
  p->hot = 0;
}

void swapcool(struct proc *p) { cool(p); }

// Heap pages go through swapfault() when swap or the TLB model is on.
int vmtracked(void) { return mem_frames || tlb_size; }

static void heat(struct proc *p, uint64 va, pte_t *pte)
{
  cool(p);
  *pte |= PTE_V;
  p->hot = va;
  sfence_vma();
}

// Page-out: the victim's content goes to a swap slot, its frame is freed.
static int evict(struct frame *f)
{
  struct proc *q = f->p;
  pte_t *pte = walk(q->pagetable, f->va, 0);
  int slot = allocslot();
  if (slot < 0)
    return -1;
  uint64 pa = PTE2PA(*pte);
  memmove(swapslot[slot], (void *)pa, PGSIZE);
  kfree((void *)pa);
  *pte = PA2PTE((uint64)slot << 12) | (PTE_FLAGS(*pte) & ~(PTE_V | PTE_TRK)) | PTE_SWAP;
  if (q->hot == f->va)
    q->hot = 0;
  tlbinval(q, f->va);   // the translation is no longer good
  st.pageouts++;
  trace("EVICT pid=%d page=%d slot=%d", q->pid, pageno(q, f->va), slot);
  f->p = 0;
  sfence_vma();
  return 0;
}

// A free frame, evicting a page if all the frames allowed are taken.
static struct frame *getframe(struct proc *p, int *victim, int *ios)
{
  int limit = mem_frames ? mem_frames : NFRAME;
  *victim = -1;
  while (framesused() >= limit) {
    struct frame *v = repl->pick(p);
    if (!v)
      return 0;
    if (v->p == p)
      *victim = pageno(p, v->va);
    if (evict(v) < 0)
      return 0;
    (*ios)++;
  }
  for (int i = 0; i < NFRAME; i++)
    if (!frames[i].p)
      return &frames[i];
  return 0;
}

// Trace the frames in the policy's order: by last reference if the policy
// says so (byref: LRU), the others in load order, as paging-policy.py
// prints them.
static void tracemem(struct proc *p, uint64 va, int hit, int victim)
{
  if (!trace_enabled)
    return;
  char buf[160];
  int n = 0, done[NFRAME];
  memset(done, 0, sizeof(done));
  for (;;) {
    struct frame *best = 0;
    for (int i = 0; i < NFRAME; i++) {
      struct frame *f = &frames[i];
      if (!f->p || done[i])
        continue;
      uint64 key = repl->byref ? f->lastref : f->loaded;
      if (!best || key < (repl->byref ? best->lastref : best->loaded))
        best = f;
    }
    if (!best || n > (int)sizeof(buf) - 16)
      break;
    done[best - frames] = 1;
    if (n)
      buf[n++] = ',';
    int pg = best->p == p ? pageno(p, best->va) : -1;
    if (pg < 0) {   // a page of another process: pid:page
      int pid = best->p->pid, k = pageno(best->p, best->va);
      char tmp[24];
      int m = 0;
      do { tmp[m++] = '0' + k % 10; k /= 10; } while (k);
      tmp[m++] = ':';
      do { tmp[m++] = '0' + pid % 10; pid /= 10; } while (pid);
      while (m)
        buf[n++] = tmp[--m];
    } else {
      char tmp[12];
      int m = 0;
      do { tmp[m++] = '0' + pg % 10; pg /= 10; } while (pg);
      while (m)
        buf[n++] = tmp[--m];
    }
  }
  buf[n] = 0;
  if (victim >= 0)
    trace("REF pid=%d page=%d %s victim=%d mem=%s", p->pid, pageno(p, va),
          hit ? "hit" : "miss", victim, buf);
  else
    trace("REF pid=%d page=%d %s victim=- mem=%s", p->pid, pageno(p, va),
          hit ? "hit" : "miss", buf);
}

// Page fault on a heap page managed by swap. Returns 0 if the page is now
// valid, 1 if memory (or swap) ran out, 2 if it was a permission problem.
int swapfault(struct proc *p, uint64 va)
{
  va = PGROUNDDOWN(va);
  pte_t *pte = walk(p->pagetable, va, 1);
  if (!pte)
    return 1;
  if (*pte & PTE_V)
    return 2;   // valid already: the fault was about permissions

  tlbref(p, va);   // the TLB model sees the access: kernel/tlb.c
  if ((*pte & PTE_TRK) && va == p->lastva) {
    // The same page as the last reference: it had stopped being valid
    // because of the TLB model (a flush), not because the program moved.
    heat(p, va, pte);
    return 0;
  }
  p->lastva = va;
  int swapping = mem_frames != 0;   // otherwise only the TLB is on: no frame limit
  if (swapping) {
    refclock++;
    st.refs++;
    p->refs++;
  }
  if (*pte & PTE_TRK) {   // resident: just a reference
    struct frame *f = findframe(p, va);
    if (f) {
      f->lastref = refclock;
      f->use = 1;
    }
    heat(p, va, pte);
    if (swapping) {
      st.hits++;
      p->hits++;
      tracemem(p, va, 1, -1);
    }
    return 0;
  }

  // Miss: the page is in swap, or has never been touched.
  int victim = -1, ios = 0;
  struct frame *f = 0;
  if (swapping) {
    st.misses++;
    p->misses++;
    if (!(f = getframe(p, &victim, &ios)))
      return 1;
  }
  char *mem = kalloc();
  if (!mem)
    return 1;
  if (*pte & PTE_SWAP) {   // page-in
    uint64 slot = PTE2PA(*pte) >> 12;
    memmove(mem, swapslot[slot], PGSIZE);
    swapfreeslot(slot);
    st.pageins++;
    ios++;
  }
  // otherwise demand zero: kalloc has cleared the page
  *pte = PA2PTE(mem) | PTE_R | PTE_W | PTE_U | PTE_A | PTE_D | PTE_TRK;
  if (f) {
    f->p = p;
    f->va = va;
    f->loaded = f->lastref = refclock;
    f->use = 1;
  }
  heat(p, va, pte);
  if (swapping)
    tracemem(p, va, 0, victim);
  diskwait(p, ios);
  return 0;
}

// The process is going away (exit, exec): its frames are free again.
// The pages and slots themselves are freed by uvmfree().
void swapforget(struct proc *p)
{
  for (int i = 0; i < NFRAME; i++)
    if (frames[i].p == p)
      frames[i].p = 0;
  p->hot = 0;
  p->lastva = 0;
  tlbforget(p);
}

// sbrk with a negative argument: free the managed pages in [from, to).
void swaprelease(struct proc *p, uint64 from, uint64 to)
{
  for (uint64 va = from; va < to; va += PGSIZE) {
    pte_t *pte = walk(p->pagetable, va, 0);
    if (!pte)
      continue;
    if (*pte & PTE_TRK) {
      struct frame *f = findframe(p, va);
      if (f)
        f->p = 0;
      kfree((void *)PTE2PA(*pte));
      *pte = 0;
      if (p->hot == va)
        p->hot = 0;
      tlbinval(p, va);
    } else if (*pte & PTE_SWAP) {
      swapfreeslot(PTE2PA(*pte) >> 12);
      *pte = 0;
    }
  }
}

// fork: the child gets its own copy of a managed page, in swap.
// Returns the child's PTE, or 0 if swap is full.
pte_t swapdup(pte_t pte)
{
  int slot = allocslot();
  if (slot < 0)
    return 0;
  void *src = (pte & PTE_SWAP) ? swapslot[PTE2PA(pte) >> 12] : (void *)PTE2PA(pte);
  memmove(swapslot[slot], src, PGSIZE);
  return PA2PTE((uint64)slot << 12) | (PTE_FLAGS(pte) & ~(PTE_V | PTE_TRK)) | PTE_SWAP;
}

void swapstats(struct proc *p)
{
  if (p->refs)
    kprintf("swap: %lu references, %lu hits, %lu misses\n", p->refs, p->hits, p->misses);
}

static void showstats(struct proc *p)
{
  if (tlb_size)
    tlbstats(p);
  if (!mem_frames && (p ? !p->refs : !st.refs))
    return;   // swap off: nothing to say
  uint64 refs = p ? p->refs : st.refs, hits = p ? p->hits : st.hits;
  uint64 misses = p ? p->misses : st.misses;
  if (p)
    kprintf("pid %d (%s): ", p->pid, p->name);
  kprintf("%lu references, %lu hits, %lu misses", refs, hits, misses);
  if (refs) {
    uint64 r = (hits * 10000 + refs / 2) / refs;   // hundredths of a percent, rounded
    kprintf(", hit rate %lu.%02lu%%", r / 100, r % 100);
  }
  kprintf("\n");
  if (!p)
    kprintf("page-ins %lu, page-outs %lu; frames %d/%d; swap slots %d/%d\n",
            st.pageins, st.pageouts, framesused(), mem_frames, nslotused, NSWAP);
}

void swaptracepolicy(void)
{
  trace("VMPOLICY replace=%s frames=%d disk=%d", repl->name, mem_frames, mem_disk);
}

long swapctl(int key, long a, long b)
{
  struct proc *p;
  switch (key) {
  case SC_FRAMES:
    if (a < 0 || a > NFRAME || (a && mem_seg))
      return -1;
    mem_frames = a;
    memset(&st, 0, sizeof(st));
    swaptracepolicy();
    return 0;
  case SC_REPLACE:
    if (a < 0 || a >= NREPL)
      return -1;
    repl = policies[a];
    memset(&st, 0, sizeof(st));
    swaptracepolicy();
    return 0;
  case SC_DISK:
    if (a < 0)
      return -1;
    mem_disk = a;
    swaptracepolicy();
    return 0;
  case SC_VMSEED:
    repl_seed(a);
    return 0;
  case SC_VMSTAT:
    if (a && !(p = findproc(a)))
      return -1;
    if (b == 1)   // quiet: the misses of process a (0 = the caller), for repltest
      return (a ? p : myproc())->misses;
    showstats(a ? findproc(a) : 0);
    return 0;
  case SC_FUTURE:   // the OPT "oracle": the references the caller will make
    p = myproc();
    if (b < 0 || b > NFUTURE)
      return -1;
    if (copyin(p->pagetable, p->future, a, b * sizeof(int)) < 0)
      return -1;
    p->nfuture = b;
    return 0;
  case SC_VMSHOW:
    kprintf("swap: frames=%d%s replace=%s disk=%d\n", mem_frames,
            mem_frames ? "" : " (no limit: swap off)", repl->name, mem_disk);
    tlbshow();
    return 0;
  }
  return tlbctl(key, a, b);
}
