// Base and bounds (OSTEP ch. 15) and segmentation (ch. 16).
//
// The MMU of RISC-V only does paging: it has no base and bounds registers
// and no segment table. GlassOS obtains the same behaviour with paging:
// each segment gets a block of *contiguous* physical memory, and its pages
// are mapped in order, so that
//
//     physical address = base + (virtual address - start of the segment)
//
// exactly as a base register would compute it. The bounds are the size of
// the segment: past it there is no mapping, and the access faults.
//
//   vm seg=bb    base and bounds: the whole address space (asize KB, code
//                at the bottom, stack at the top, free space in between) is
//                one block. Everything is mapped rwx: no protection inside.
//   vm seg=on    segmentation: three segments, code (r-x), heap (data and
//                heap, rw-, grows with sbrk) and stack (rw-, grows down).
//
// The blocks come from "segment memory", a contiguous area of 1 MB set
// aside at boot and handed out first fit (or best, worst, next fit: "vm fit="). Holes between blocks are
// external fragmentation (ch. 16.6): "compact" moves the blocks together.
#include "defs.h"
#include "riscv.h"
#include "proc.h"
#include "seg.h"
#include "../include/syscall.h"

#define NARENA 256   // pages of segment memory: 1 MB

static uint64 arena;                 // physical address of the first page
static pagetable_t owner[NARENA];    // the address space using each page (0 = free)
static char ownseg[NARENA];          // which of its segments
int mem_seg;                         // SEG_OFF, SEG_BB, SEG_ON: for the next exec
int bb_pages = 16;                   // base and bounds: size of the address space

static const char *segname[] = { "code", "heap", "stack" };

int inarena(uint64 pa)
{
  return arena && pa >= arena && pa < arena + NARENA * PGSIZE;
}

static uint64 pageaddr(int i) { return arena + (uint64)i * PGSIZE; }

// Placement policies (OSTEP ch. 17.3): which hole a block of n pages goes in.
int seg_fit = FIT_FIRST;
static const char *fitname[] = { "first", "best", "worst", "next" };
static int rover;   // next fit: where the last search ended

// The block goes at the start of the hole the policy chooses. -1 if no
// hole is big enough. Next fit is first fit that starts looking where the
// last search ended, and wraps around.
static int arenaalloc(int n, pagetable_t pt, int s)
{
  int hstart[NARENA], hlen[NARENA], nh = 0;
  for (int i = 0; i < NARENA;) {   // the holes, in address order
    if (owner[i]) {
      i++;
      continue;
    }
    hstart[nh] = i;
    while (i < NARENA && !owner[i])
      i++;
    hlen[nh] = i - hstart[nh];
    nh++;
  }
  int first = 0;
  if (seg_fit == FIT_NEXT)
    while (first < nh && hstart[first] < rover)
      first++;
  int pick = -1, picklen = 0;
  for (int k = 0; k < nh; k++) {
    int h = (first + k) % nh;
    if (hlen[h] < n)
      continue;
    if (pick < 0 || (seg_fit == FIT_BEST && hlen[h] < picklen) ||
        (seg_fit == FIT_WORST && hlen[h] > picklen)) {
      pick = hstart[h];
      picklen = hlen[h];
      if (seg_fit == FIT_FIRST || seg_fit == FIT_NEXT)
        break;
    }
  }
  if (pick < 0)
    return -1;
  for (int j = 0; j < n; j++) {
    owner[pick + j] = pt;
    ownseg[pick + j] = s;
    memset((void *)pageaddr(pick + j), 0, PGSIZE);
  }
  rover = (pick + n) % NARENA;
  return pick;
}

static void arenafree(int i, int n)
{
  for (int j = 0; j < n; j++)
    owner[i + j] = 0;
}

// The page table is going away: its blocks are free again (called by uvmfree).
void segfreeall(pagetable_t pt)
{
  for (int i = 0; i < NARENA; i++)
    if (owner[i] == pt)
      owner[i] = 0;
}

static int freestats(int *holes, int *largest)
{
  int total = 0, run = 0;
  *holes = *largest = 0;
  for (int i = 0; i <= NARENA; i++) {
    if (i < NARENA && !owner[i]) {
      run++;
      total++;
      continue;
    }
    if (run) {
      (*holes)++;
      if (run > *largest)
        *largest = run;
    }
    run = 0;
  }
  return total;
}

// Map the pages of segment s in the page table, in physical order.
static void segmap(pagetable_t pt, struct seg *s, uint64 from, uint64 to)
{
  for (uint64 va = from; va < to; va += PGSIZE) {
    pte_t *pte = walk(pt, va, 1);
    if (!pte)
      panic("segmap");
    *pte = PA2PTE(segpa(s, va)) | s->perm | PTE_U | PTE_V | PTE_A | PTE_D;
  }
}

// Physical address of va in segment s: what the hardware of ch. 15-16 does.
uint64 segpa(struct seg *s, uint64 va)
{
  if (s->grows < 0)   // the stack: the base is the top, the offset negative
    return s->base - (s->vend - va);
  return s->base + (va - s->vstart);
}

static int blockof(struct seg *s)
{
  uint64 low = s->grows < 0 ? s->base - (s->vend - s->vstart) : s->base;
  return (low - arena) / PGSIZE;
}

static int npages(struct seg *s) { return (s->vend - s->vstart) / PGSIZE; }

// Turn an address space built with ordinary pages (by exec or fork) into
// segments: each segment gets a contiguous block, the content of its pages
// is copied there, and the old pages are freed.
int segconvert(pagetable_t pt, struct region *rg, int mode, int bbpages, struct segtab *t)
{
  memset(t, 0, sizeof(*t));
  t->mode = mode;
  if (mode == SEG_BB) {
    t->nseg = 1;
    t->s[0] = (struct seg){ USER_BASE, USER_BASE + (uint64)bbpages * PGSIZE, 0, 1,
                            PTE_R | PTE_W | PTE_X };
  } else {
    uint64 hstart = rg[RG_DATA].end > rg[RG_DATA].start ? rg[RG_DATA].start : rg[RG_HEAP].start;
    t->nseg = 3;
    t->s[SEG_CODE] = (struct seg){ PGROUNDDOWN(rg[RG_CODE].start), PGROUNDDOWN(hstart), 0, 1,
                                   PTE_R | PTE_X };
    t->s[SEG_HEAP] = (struct seg){ PGROUNDDOWN(hstart), PGROUNDUP(rg[RG_HEAP].end), 0, 1,
                                   PTE_R | PTE_W };
    t->s[SEG_STACK] = (struct seg){ rg[RG_STACK].start, rg[RG_STACK].end, 0, -1,
                                    PTE_R | PTE_W };
  }
  // First all the blocks: if one does not fit, nothing has changed.
  // The heap goes last, so that it can grow in place if the space after it is free.
  static const int order[] = { SEG_CODE, SEG_STACK, SEG_HEAP };
  for (int k = 0; k < t->nseg; k++) {
    int i = t->nseg == 1 ? 0 : order[k];
    struct seg *s = &t->s[i];
    int n = npages(s), b = arenaalloc(n ? n : 0, pt, i);
    if (b < 0) {
      segfreeall(pt);
      trace("SEGFAIL seg=%s pages=%d", segname[i], n);
      return -1;
    }
    s->base = pageaddr(b) + (s->grows < 0 ? (uint64)n * PGSIZE : 0);
  }
  for (int i = 0; i < t->nseg; i++) {
    struct seg *s = &t->s[i];
    for (uint64 va = s->vstart; va < s->vend; va += PGSIZE) {
      pte_t *pte = walk(pt, va, 0);
      if (pte && (*pte & PTE_V)) {
        uint64 old = PTE2PA(*pte);
        memmove((void *)segpa(s, va), (void *)old, PGSIZE);
        if (!inarena(old))
          kfree((void *)old);
        *pte = 0;
      }
    }
    segmap(pt, s, s->vstart, s->vend);
  }
  sfence_vma();
  return 0;
}

// sbrk in a segmented process: the heap segment grows or shrinks to end at
// "end". Base and bounds: the heap only moves inside the block.
int segsbrk(struct proc *p, uint64 end)
{
  struct segtab *t = &p->segs;
  if (t->mode == SEG_BB)
    return end <= p->rg[RG_STACK].start ? 0 : -1;
  struct seg *s = &t->s[SEG_HEAP];
  uint64 vend = PGROUNDUP(end);
  int n = npages(s), want = (vend - s->vstart) / PGSIZE, b = blockof(s);
  if (want < n) {   // shrink: the tail of the block is free again
    for (uint64 va = vend; va < s->vend; va += PGSIZE)
      *walk(p->pagetable, va, 0) = 0;
    arenafree(b + want, n - want);
    s->vend = vend;
    sfence_vma();
    return 0;
  }
  if (want == n)
    return 0;
  // Grow in place, if the pages after the block are free.
  int j = n;
  while (j < want && b + j < NARENA && !owner[b + j])
    j++;
  if (j == want) {
    for (j = n; j < want; j++) {
      owner[b + j] = p->pagetable;
      ownseg[b + j] = SEG_HEAP;
      memset((void *)pageaddr(b + j), 0, PGSIZE);
    }
    uint64 old = s->vend;
    s->vend = vend;
    segmap(p->pagetable, s, old, vend);
    sfence_vma();
    return 0;
  }
  // Otherwise the segment must move to a hole big enough (relocation).
  int nb = arenaalloc(want, p->pagetable, SEG_HEAP);
  if (nb < 0) {
    int holes, largest, free = freestats(&holes, &largest);
    trace("SEGFAIL pid=%d seg=heap pages=%d free=%d largest=%d", p->pid, want, free, largest);
    return -1;
  }
  memmove((void *)pageaddr(nb), (void *)pageaddr(b), (uint64)n * PGSIZE);
  arenafree(b, n);
  trace("SEGMOVE pid=%d seg=heap from=0x%lx to=0x%lx pages=%d", p->pid, s->base,
        pageaddr(nb), want);
  s->base = pageaddr(nb);
  s->vend = vend;
  segmap(p->pagetable, s, s->vstart, vend);
  sfence_vma();
  return 0;
}

static struct proc *ownerproc(pagetable_t pt)
{
  for (struct proc *p = procs; p < &procs[NPROC]; p++)
    if (p->state != UNUSED && p->pagetable == pt)
      return p;
  return 0;
}

// Compaction (ch. 16.6): move every block down to the first free page, in
// order, so that the free space becomes a single hole. The process does not
// notice: only the base changes, and with it the page table.
int segcompact(void)
{
  int to = 0, moved = 0;
  for (int i = 0; i < NARENA;) {
    if (!owner[i]) {
      i++;
      continue;
    }
    pagetable_t pt = owner[i];
    int s = ownseg[i], n = 0;
    while (i + n < NARENA && owner[i + n] == pt && ownseg[i + n] == s)
      n++;
    if (i != to) {
      struct proc *p = ownerproc(pt);
      memmove((void *)pageaddr(to), (void *)pageaddr(i), (uint64)n * PGSIZE);
      for (int k = 0; k < n; k++)
        owner[i + k] = 0;
      for (int k = 0; k < n; k++) {
        owner[to + k] = pt;
        ownseg[to + k] = s;
      }
      if (p) {
        struct seg *sg = &p->segs.s[s];
        sg->base -= (uint64)(i - to) * PGSIZE;
        segmap(pt, sg, sg->vstart, sg->vend);
        trace("SEGMOVE pid=%d seg=%s from=0x%lx to=0x%lx pages=%d", p->pid,
              p->segs.mode == SEG_BB ? "all" : segname[s], pageaddr(i), pageaddr(to), n);
      }
      moved += n;
    }
    to += n;
    i += n;
  }
  sfence_vma();
  return moved;
}

// ---- looking at it ----

static void showarena(void)
{
  int holes, largest, free = freestats(&holes, &largest);
  kprintf("segment memory 0x%lx-0x%lx: %d pages of 4 KB, %s fit\n", arena,
          arena + NARENA * PGSIZE, NARENA, fitname[seg_fit]);
  // One character per page: the pid's letter (a = pid 1), '.' if free.
  for (int i = 0; i < NARENA; i += 64) {
    char line[65];
    for (int j = 0; j < 64; j++) {
      struct proc *p = owner[i + j] ? ownerproc(owner[i + j]) : 0;
      line[j] = !owner[i + j] ? '.' : p ? 'a' + (p->pid - 1) % 26 : '?';
    }
    line[64] = 0;
    kprintf("  0x%lx  %s\n", pageaddr(i), line);
  }
  for (int i = 0; i < NARENA;) {
    int n = 1;
    while (i + n < NARENA && owner[i + n] == owner[i] && (!owner[i] || ownseg[i + n] == ownseg[i]))
      n++;
    if (owner[i]) {
      struct proc *p = ownerproc(owner[i]);
      kprintf("  0x%lx %4d KB  pid %d (%s) %s\n", pageaddr(i), n * 4, p ? p->pid : 0,
              p ? p->name : "?", p && p->segs.mode == SEG_BB ? "all" : segname[(int)ownseg[i]]);
    } else {
      kprintf("  0x%lx %4d KB  free\n", pageaddr(i), n * 4);
    }
    i += n;
  }
  kprintf("free: %d KB in %d hole%s, the largest %d KB\n", free * 4, holes,
          holes == 1 ? "" : "s", largest * 4);
}

static void showsegs(struct proc *p)
{
  struct segtab *t = &p->segs;
  char perm[4];
  if (t->mode == SEG_BB) {
    struct seg *s = &t->s[0];
    kprintf("pid %d (%s): base and bounds\n", p->pid, p->name);
    kprintf("  base 0x%lx  bounds 0x%lx (%d KB)  virtual 0x%lx-0x%lx\n", s->base,
            s->vend - s->vstart, npages(s) * 4, s->vstart, s->vend);
    return;
  }
  kprintf("pid %d (%s): segmentation\n", p->pid, p->name);
  kprintf("SEGMENT  VIRTUAL                BASE        SIZE    GROWS     PROT\n");
  for (int i = 0; i < t->nseg; i++) {
    struct seg *s = &t->s[i];
    perm[0] = s->perm & PTE_R ? 'r' : '-';
    perm[1] = s->perm & PTE_W ? 'w' : '-';
    perm[2] = s->perm & PTE_X ? 'x' : '-';
    perm[3] = 0;
    kprintf("%-8s 0x%08lx-0x%08lx  0x%lx  %3d KB  %-8s  %s\n", segname[i], s->vstart,
            s->vend, s->base, npages(s) * 4, s->grows > 0 ? "positive" : "negative", perm);
  }
}

// xlate: the translation of va as the hardware of ch. 15-16 would do it,
// checked against the page table.
static int xlate(struct proc *p, uint64 va)
{
  struct segtab *t = &p->segs;
  uint64 pa = 0;
  kprintf("pid %d (%s), virtual address 0x%lx\n", p->pid, p->name, va);
  if (t->mode == SEG_BB) {
    struct seg *s = &t->s[0];
    uint64 off = va - USER_BASE, bounds = s->vend - s->vstart;
    kprintf("  offset = 0x%lx - 0x%lx = 0x%lx", va, (uint64)USER_BASE, off);
    if (va < USER_BASE || off >= bounds) {
      kprintf("  >= bounds 0x%lx: out of bounds, exception\n", bounds);
      return 0;
    }
    pa = s->base + off;
    kprintf("  < bounds 0x%lx: ok\n  physical = base 0x%lx + 0x%lx = 0x%lx\n", bounds,
            s->base, off, pa);
  } else {
    struct seg *s = 0;
    int i;
    for (i = 0; i < t->nseg; i++)
      if (va >= t->s[i].vstart && va < t->s[i].vend)
        break;
    if (i == t->nseg) {
      kprintf("  in no segment: out of bounds, exception (segmentation fault)\n");
      return 0;
    }
    s = &t->s[i];
    if (s->grows > 0) {
      pa = s->base + (va - s->vstart);
      kprintf("  segment %s, grows positive: offset = 0x%lx - 0x%lx = 0x%lx < size 0x%lx\n",
              segname[i], va, s->vstart, va - s->vstart, s->vend - s->vstart);
      kprintf("  physical = base 0x%lx + 0x%lx = 0x%lx\n", s->base, va - s->vstart, pa);
    } else {
      pa = s->base - (s->vend - va);
      kprintf("  segment %s, grows negative: offset = 0x%lx - 0x%lx = -0x%lx, |offset| <= size 0x%lx\n",
              segname[i], va, s->vend, s->vend - va, s->vend - s->vstart);
      kprintf("  physical = base 0x%lx - 0x%lx = 0x%lx\n", s->base, s->vend - va, pa);
    }
  }
  pte_t *pte = walk(p->pagetable, va, 0);
  if (pte && (*pte & PTE_V))
    kprintf("  page table: 0x%lx (the same)\n", PTE2PA(*pte) + (va & (PGSIZE - 1)));
  return 0;
}

void seginit(void)
{
  // kalloc hands out the free list from the top down: right after boot,
  // NARENA calls give contiguous pages.
  uint64 prev = 0;
  for (int i = 0; i < NARENA; i++) {
    uint64 pa = (uint64)kalloc();
    if (!pa || (prev && pa != prev - PGSIZE))
      panic("seginit: segment memory is not contiguous");
    prev = pa;
  }
  arena = prev;
  bootlog("seg", "ch. 15-17", "segment memory 0x%lx-0x%lx (%d KB) for base and bounds and segments",
          arena, arena + NARENA * PGSIZE, NARENA * 4);
}

void segshowmode(void)
{
  if (mem_seg == SEG_OFF)
    kprintf("segments: off (paging); vm seg=bb or seg=on for new programs\n");
  else if (mem_seg == SEG_BB)
    kprintf("segments: base and bounds, address space %d KB (asize=)\n", bb_pages * 4);
  else
    kprintf("segments: on (code, heap, stack)\n");
  if (mem_seg != SEG_OFF)
    kprintf("segment memory: %s fit (vm fit=first|best|worst|next)\n", fitname[seg_fit]);
}

long segctl(int key, long a, long b)
{
  struct proc *p;
  switch (key) {
  case SC_SEGMODE:   // a = SEG_*, b = address space in KB for base and bounds
    if (a < SEG_OFF || a > SEG_ON)
      return -1;
    if (a != SEG_OFF && (mem_frames || tlb_size))
      return -2;   // segments and swap/TLB do not mix
    if (b) {
      if (b < 32 || b > NARENA * 4 || b % 4)
        return -1;
      bb_pages = b / 4;
    }
    mem_seg = a;
    return 0;
  case SC_SEGSHOW:   // a = pid (0: segment memory)
    if (!a) {
      showarena();
      return 0;
    }
    if (!(p = findproc(a)) || !p->segs.mode)
      return -1;
    showsegs(p);
    return 0;
  case SC_XLATE:
    if (!(p = findproc(a)) || !p->segs.mode)
      return -1;
    return xlate(p, b);
  case SC_SEGFIT:
    if (a < 0 || a >= FIT_COUNT)
      return -1;
    seg_fit = a;
    rover = 0;
    return 0;
  case SC_COMPACT: {
    int moved = segcompact();
    trace("COMPACT pages=%d", moved);
    return moved;
  }
  }
  return -1;
}
