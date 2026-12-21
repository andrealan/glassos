// The address space of a process (OSTEP ch. 13-16, 18, 20).
//
// Each process has a list of regions (code, rodata, data, heap, guard,
// stack): the parts of its address space it may use, with their
// permissions. The page table says which pages are there *now*; the regions
// say which pages *may* be there. The difference is handled by page faults:
//   - a page inside a region, not there yet: allocated now (lazy allocation);
//   - an address outside every region: segmentation fault;
//   - an access the region does not allow (writing code): protection fault;
//   - the guard page below the stack: stack overflow.
#include "defs.h"
#include "riscv.h"
#include "proc.h"
#include "swap.h"
#include "../include/syscall.h"

int mem_lazy;   // 1: sbrk only moves the break; pages arrive at the first access

static const char *rgname[NREGION] = {
  [RG_CODE] "code", [RG_RODATA] "rodata", [RG_DATA] "data",
  [RG_HEAP] "heap", [RG_GUARD] "guard", [RG_STACK] "stack",
};

enum { F_OK, F_SEGV, F_PROT, F_STACK, F_NOMEM };
static const char *fname[] = {
  [F_OK] "lazy", [F_SEGV] "segv", [F_PROT] "prot", [F_STACK] "stack", [F_NOMEM] "nomem",
};

static int findregion(struct proc *p, uint64 va)
{
  for (int i = 0; i < NREGION; i++)
    if (va >= p->rg[i].start && va < p->rg[i].end)
      return i;
  // the last page of the heap is whole, even if the break is in its middle
  struct region *h = &p->rg[RG_HEAP];
  if (h->end > h->start && va >= h->start && va < PGROUNDUP(h->end))
    return RG_HEAP;
  return -1;
}

static void permstr(int perm, char *s)
{
  s[0] = perm & PTE_R ? 'r' : '-';
  s[1] = perm & PTE_W ? 'w' : '-';
  s[2] = perm & PTE_X ? 'x' : '-';
  s[3] = 0;
}

// A page fault at va, for an access that needs the permissions in need.
// Returns F_OK if a page was allocated: the access can be retried.
static int fault(struct proc *p, uint64 va, int need, int *region)
{
  int r = findregion(p, va);
  *region = r;
  if (r < 0)
    return F_SEGV;
  if (r == RG_GUARD)
    return F_STACK;
  if ((p->rg[r].perm & need) != need)
    return F_PROT;
  pte_t *pte = walk(p->pagetable, va, 0);
  if (r == RG_HEAP && (vmtracked() || (pte && (*pte & (PTE_TRK | PTE_SWAP))))) {
    int s = swapfault(p, va);   // a heap page tracked by swap or the TLB: kernel/swap.c
    return s == 0 ? F_OK : s == 2 ? F_PROT : F_NOMEM;
  }
  if (pte && (*pte & PTE_V))
    return F_PROT;   // the page is there: the fault was about permissions
  if (uvmmap(p->pagetable, PGROUNDDOWN(va), p->rg[r].perm | PTE_U) < 0)
    return F_NOMEM;
  sfence_vma();
  p->nfaults++;
  return F_OK;
}

// Used by copyin/copyout: 0 if the page is now there.
int vmfault(struct proc *p, uint64 va, int need)
{
  int r, f = fault(p, va, need, &r);
  if (f != F_OK || !vmtracked())   // with swap or the TLB on, REF and TLB events say it all
  trace("FAULT pid=%d va=0x%lx region=%s type=%s from=kernel", p->pid, va,
        r >= 0 ? rgname[r] : "none", fname[f]);
  return f == F_OK ? 0 : -1;
}

// Page fault from user mode (scause 12, 13 or 15).
void userfault(struct proc *p, uint64 scause, uint64 va)
{
  int need = scause == 12 ? PTE_X : scause == 13 ? PTE_R : PTE_W;
  const char *access = scause == 12 ? "execute" : scause == 13 ? "read" : "write";
  int r, f = fault(p, va, need, &r);
  if (f != F_OK || !vmtracked())
  trace("FAULT pid=%d va=0x%lx region=%s type=%s", p->pid, va,
        r >= 0 ? rgname[r] : "none", fname[f]);
  if (f == F_OK)
    return;   // usertrapret() repeats the instruction, which now finds the page

  char perm[4];
  kprintf("[kernel] pid %d (%s): %s at 0x%lx, sepc=0x%lx: ", p->pid, p->name,
          access, va, r_sepc());
  switch (f) {
  case F_SEGV:
    if (p->segs.mode == SEG_BB)
      kprintf("beyond the bounds (base and bounds)");
    else if (p->segs.mode)
      kprintf("in no segment, or beyond its size (segmentation fault)");
    else
      kprintf("no region contains this address (segmentation fault)");
    break;
  case F_PROT:
    if (p->segs.mode == SEG_ON) {
      int s = r == RG_CODE || r == RG_RODATA ? SEG_CODE : r == RG_STACK ? SEG_STACK : SEG_HEAP;
      permstr(p->segs.s[s].perm, perm);
      kprintf("segment %s is %s (protection fault)", s == SEG_CODE ? "code" :
              s == SEG_STACK ? "stack" : "heap", perm);
      break;
    }
    permstr(p->rg[r].perm, perm);
    kprintf("region %s is %s (protection fault)", rgname[r], perm);
    break;
  case F_STACK:
    kprintf(p->segs.mode ? "below the stack segment (stack overflow)"
                         : "guard page below the stack (stack overflow)");
    break;
  default:
    kprintf("out of physical memory");
  }
  kprintf(": process killed\n");
  kexit(-1);
}

// sbrk(n): move the end of the heap by n bytes; returns the old end.
long vmsbrk(long n)
{
  struct proc *p = myproc();
  struct region *h = &p->rg[RG_HEAP];
  uint64 old = h->end;
  if (n < 0 && (uint64)-n > old - h->start)
    return -1;
  if (n > 0 && (uint64)n > p->rg[RG_GUARD].start - old)
    return -1;
  uint64 new = old + n;
  if (p->segs.mode) {   // base and bounds or segments: kernel/seg.c
    if (segsbrk(p, new) < 0)
      return -1;
    h->end = new;
    trace("SBRK pid=%d old=0x%lx new=0x%lx", p->pid, old, new);
    return old;
  }
  if (n > 0 && !mem_lazy && !vmtracked()) {   // with swap or the TLB on, always on demand
    for (uint64 va = PGROUNDUP(old); va < PGROUNDUP(new); va += PGSIZE)
      if (uvmmap(p->pagetable, va, h->perm | PTE_U) < 0) {
        uvmunmap(p->pagetable, PGROUNDUP(old), va);
        return -1;
      }
  }
  if (n < 0) {
    swaprelease(p, PGROUNDUP(new), PGROUNDUP(old));
    uvmunmap(p->pagetable, PGROUNDUP(new), PGROUNDUP(old));
    sfence_vma();
  }
  h->end = new;
  trace("SBRK pid=%d old=0x%lx new=0x%lx", p->pid, old, new);
  return old;
}

long vmctl(int key, long a, long b)
{
  (void)b;
  switch (key) {
  case SC_LAZY:
    mem_lazy = a != 0;
    return 0;
  case SC_FREEPAGES:
    return nfreepages;
  case SC_VMSHOW:
    kprintf("memory: lazy=%d (heap pages %s)\n", mem_lazy,
            mem_lazy || vmtracked() ? "allocated at the first access" : "allocated by sbrk");
    segshowmode();
    return swapctl(key, a, b);
  }
  if (key >= SC_SEGMODE && key <= SC_SEGFIT)
    return segctl(key, a, b);
  return swapctl(key, a, b);   // the swap keys: kernel/swap.c
}

// ---- vmmap and vtop: looking inside an address space ----

static struct proc *getproc(int pid)
{
  return pid == 0 ? myproc() : findproc(pid);
}

// Pages of [from, to) in memory (want = PTE_V | PTE_TRK) or in swap (PTE_SWAP).
static int countpages(pagetable_t pt, uint64 from, uint64 to, int want)
{
  int n = 0;
  for (uint64 va = PGROUNDDOWN(from); va < to; va += PGSIZE) {
    pte_t *pte = walk(pt, va, 0);
    if (pte && (*pte & want))
      n++;
  }
  return n;
}

// vmmap(pid): the regions, the pages really present and the page table size.
int vmmap(int pid)
{
  struct proc *p = getproc(pid);
  if (!p || !p->pagetable)
    return -1;
  pagetable_t pt = p->pagetable;
  kprintf("pid %d (%s): page table 0x%lx, heap %s\n", p->pid, p->name, (uint64)pt,
          p->segs.mode == SEG_BB ? "in the base and bounds block" : p->segs.mode ? "a segment" :
          mem_frames ? "managed by swap" : tlb_size ? "tracked by the TLB model" : mem_lazy ? "lazy" : "eager");
  kprintf("REGION  START       END         PERM  PAGES  PRESENT  SWAPPED\n");
  int total = 0, swapped = 0;
  for (int i = 0; i < NREGION; i++) {
    struct region *r = &p->rg[i];
    uint64 end = PGROUNDUP(r->end);
    int pages = (end - PGROUNDDOWN(r->start)) / PGSIZE;
    int res = r->end > r->start ? countpages(pt, r->start, end, PTE_V | PTE_TRK) : 0;
    int sw = r->end > r->start ? countpages(pt, r->start, end, PTE_SWAP) : 0;
    char perm[4];
    permstr(r->perm, perm);
    kprintf("%-7s 0x%08lx  0x%08lx  %s   %-6d %-8d %d\n", rgname[i], r->start, r->end,
            perm, r->end > r->start ? pages : 0, res, sw);
    total += res;
    swapped += sw;
  }
  // Page table pages: the root, the level-1 table, the level-0 tables.
  int l0 = 0, l1 = 0;
  if (pt[1] & PTE_V) {
    l1 = 1;
    pagetable_t t = (pagetable_t)PTE2PA(pt[1]);
    for (int i = 0; i < 512; i++)
      if (t[i] & PTE_V)
        l0++;
  }
  kprintf("present pages: %d (%d KB), in swap: %d; page faults resolved: %d\n",
          total, total * 4, swapped, p->nfaults);
  if (p->segs.mode == SEG_BB) {
    int all = countpages(pt, p->segs.s[0].vstart, p->segs.s[0].vend, PTE_V);
    kprintf("base and bounds: %d pages allocated, %d of them in no region "
            "(unused: page 0, the free space between heap and stack)\n", all, all - total);
  } else if (p->segs.mode) {
    kprintf("segments: \"segs %d\" shows the segment table\n", p->pid);
  }
  swapstats(p);
  kprintf("page table: %d pages (%d KB) = 1 root + %d level-1 + %d level-0\n",
          1 + l1 + l0, (1 + l1 + l0) * 4, l1, l0);
  kprintf("a linear table for the same 1 GB would take %d entries x 8 bytes = %d KB\n",
          (int)((USER_TOP - USER_BASE) / PGSIZE), (int)((USER_TOP - USER_BASE) / PGSIZE * 8 / 1024));
  return 0;
}

static void ptebits(pte_t pte, char *s)
{
  const char *names = "VRWXUGADTS";   // T, S: the software bits of swap.h
  for (int i = 0; i < 10; i++)
    s[i] = pte & (1L << i) ? names[i] : '-';
  s[10] = 0;
}

// vtop(pid, va): the translation of va, level by level (OSTEP ch. 20).
int vtop(int pid, uint64 va)
{
  struct proc *p = getproc(pid);
  if (!p || !p->pagetable)
    return -1;
  if (va >> 39)
    return -1;
  kprintf("pid %d (%s), virtual address 0x%lx\n", p->pid, p->name, va);
  kprintf("  VPN[2] = %d   VPN[1] = %d   VPN[0] = %d   offset = 0x%03lx\n",
          (int)PX(2, va), (int)PX(1, va), (int)PX(0, va), va & (PGSIZE - 1));
  pagetable_t t = p->pagetable;
  for (int level = 2; level >= 0; level--) {
    int idx = PX(level, va);
    pte_t pte = t[idx];
    char bits[11];
    ptebits(pte, bits);
    kprintf("  level %d: table 0x%lx [%3d] = 0x%016lx %s", level, (uint64)t, idx, pte, bits);
    if (!(pte & PTE_V)) {
      int r = findregion(p, va);
      kprintf("  not valid\n");
      if (level == 0 && (pte & PTE_TRK))
        kprintf("  in memory at 0x%lx, but not the page in use: the next access is a reference (swap)\n",
                PTE2PA(pte));
      else if (level == 0 && (pte & PTE_SWAP))
        kprintf("  in swap, slot %lu (the PPN field holds the slot): the next access is a page-in\n",
                PTE2PA(pte) >> 12);
      else if (r < 0)
        kprintf("  no region: an access is a segmentation fault\n");
      else if (r == RG_GUARD)
        kprintf("  guard page: an access is a stack overflow\n");
      else
        kprintf("  region %s: the first access will allocate the page (page fault)\n", rgname[r]);
      return 0;
    }
    if (pte & (PTE_R | PTE_W | PTE_X)) {   // leaf: a page, or a gigapage at level 2
      uint64 size = 1UL << (12 + 9 * level);
      uint64 pa = PTE2PA(pte) + (va & (size - 1));
      kprintf("  -> %s 0x%lx\n", level == 2 ? "gigapage" : level == 1 ? "megapage" : "page",
              PTE2PA(pte));
      kprintf("  physical address 0x%lx", pa);
      if (!(pte & PTE_U))
        kprintf(" (no U bit: only the kernel can use it)");
      kprintf("\n");
      return 0;
    }
    t = (pagetable_t)PTE2PA(pte);
    kprintf("  -> table 0x%lx\n", (uint64)t);
  }
  return 0;
}
