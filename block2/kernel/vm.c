// Virtual memory with Sv39 (OSTEP ch. 18-20).
//
// Each process has its own address space. This file handles the page
// tables; kernel/vmspace.c handles the regions, page faults and sbrk.
//
// Layout of the root table (512 entries of 1 GB each):
//   index 0: devices (UART...), kernel gigapage, no U bit
//   index 1: user memory, 4 KB pages
//   index 2: RAM, kernel gigapage with an identity mapping (VA = PA)
#include "defs.h"
#include "riscv.h"
#include "proc.h"
#include "swap.h"

pagetable_t kernel_pt;

void kvminit(void)
{
  kernel_pt = kalloc();
  kernel_pt[0] = PA2PTE(0) | PTE_V | PTE_R | PTE_W | PTE_A | PTE_D;
  kernel_pt[2] = PA2PTE(0x80000000UL) | PTE_V | PTE_R | PTE_W | PTE_X | PTE_A | PTE_D;
  kvmuse(kernel_pt);
  bootlog("vm", "ch. 18-20", "kernel page table 0x%lx: devices 0-1 GB, RAM 2-3 GB (identity)", (uint64)kernel_pt);
  bootlog("vm", "ch. 18-20", "Sv39 on, satp 0x%lx; user space 0x%lx-0x%lx", r_satp(), USER_BASE, USER_TOP);
  bootlog("vm", "ch. 13-16", "regions: code rodata data heap guard stack; heap %s",
          mem_lazy ? "on demand (page faults)" : "allocated by sbrk");
}

void kvmuse(pagetable_t pt)
{
  w_satp(MAKE_SATP(pt));
  sfence_vma();
}

// Find the level-0 PTE for va, creating intermediate tables if alloc is set.
pte_t *walk(pagetable_t pt, uint64 va, int alloc)
{
  for (int level = 2; level > 0; level--) {
    pte_t *pte = &pt[PX(level, va)];
    if (*pte & PTE_V) {
      if (*pte & (PTE_R | PTE_W | PTE_X))
        return 0;   // kernel gigapage: not user memory
      pt = (pagetable_t)PTE2PA(*pte);
    } else {
      if (!alloc)
        return 0;
      pagetable_t n = kalloc();
      if (!n)
        return 0;
      *pte = PA2PTE(n) | PTE_V;
      pt = n;
    }
  }
  return &pt[PX(0, va)];
}

pagetable_t uvmcreate(void)
{
  pagetable_t pt = kalloc();
  if (!pt)
    return 0;
  pt[0] = kernel_pt[0];
  pt[2] = kernel_pt[2];
  return pt;
}

// Allocate a physical page and map it at user address va.
int uvmmap(pagetable_t pt, uint64 va, int perm)
{
  if (va < USER_BASE || va >= USER_TOP)
    return -1;
  pte_t *pte = walk(pt, va, 1);
  if (!pte || (*pte & PTE_V))
    return -1;
  void *mem = kalloc();
  if (!mem)
    return -1;
  *pte = PA2PTE(mem) | perm | PTE_V | PTE_A | PTE_D;
  return 0;
}

// Free the pages mapped in [from, to) (sbrk with a negative argument).
void uvmunmap(pagetable_t pt, uint64 from, uint64 to)
{
  for (uint64 va = from; va < to; va += PGSIZE) {
    pte_t *pte = walk(pt, va, 0);
    if (pte && (*pte & PTE_V)) {
      if (!inarena(PTE2PA(*pte)))   // segment pages are freed by kernel/seg.c
        kfree((void *)PTE2PA(*pte));
      *pte = 0;
    }
  }
}

static void freetree(pagetable_t t, int level)
{
  for (int i = 0; i < 512; i++) {
    pte_t pte = t[i];
    if (level == 0 && (pte & PTE_SWAP)) {   // a page in swap: free its slot
      swapfreeslot(PTE2PA(pte) >> 12);
      continue;
    }
    if (!(pte & (PTE_V | PTE_TRK)))
      continue;
    if (level == 0) {
      if (!inarena(PTE2PA(pte)))
        kfree((void *)PTE2PA(pte));
    }
    else
      freetree((pagetable_t)PTE2PA(pte), level - 1);
  }
  kfree(t);
}

// Free all user memory and the root table.
void uvmfree(pagetable_t pt)
{
  segfreeall(pt);   // the blocks of segment memory of this address space
  if (pt[1] & PTE_V)
    freetree((pagetable_t)PTE2PA(pt[1]), 1);
  kfree(pt);
}

static int copytree(pagetable_t src, pagetable_t dst, int level)
{
  for (int i = 0; i < 512; i++) {
    pte_t pte = src[i];
    if (level == 0 && (pte & (PTE_TRK | PTE_SWAP))) {
      // a page managed by swap: the child's copy starts in swap
      if (!(dst[i] = swapdup(pte)))
        return -1;
      continue;
    }
    if (!(pte & PTE_V))
      continue;
    void *mem = kalloc();
    if (!mem)
      return -1;
    if (level == 0) {
      memmove(mem, (void *)PTE2PA(pte), PGSIZE);
      dst[i] = PA2PTE(mem) | PTE_FLAGS(pte);
    } else {
      dst[i] = PA2PTE(mem) | PTE_V;
      if (copytree((pagetable_t)PTE2PA(pte), mem, level - 1) < 0)
        return -1;
    }
  }
  return 0;
}

// fork(): copy user memory page by page (copy-on-write is the lab
// docs/lab-cow.md).
int uvmcopy(pagetable_t old, pagetable_t new)
{
  if (!(old[1] & PTE_V))
    return 0;
  pagetable_t t = kalloc();
  if (!t)
    return -1;
  new[1] = PA2PTE(t) | PTE_V;
  return copytree((pagetable_t)PTE2PA(old[1]), t, 1);
}

// Physical address of the user page containing va, checking permissions.
// If the page is not there yet but belongs to a region of the running
// process (a heap page with lazy allocation), it is allocated now: the
// kernel does what a page fault would have done.
static uint64 userpage(pagetable_t pt, uint64 va, int need)
{
  if (va < USER_BASE || va >= USER_TOP)
    return 0;
  pte_t *pte = walk(pt, va, 0);
  // A few tries: with a slow swap device the process may sleep in vmfault,
  // and meanwhile another process may take the page away again.
  for (int tries = 0; (!pte || !(*pte & PTE_V)) && tries < 4; tries++) {
    struct proc *p = myproc();
    if (!p || p->pagetable != pt || vmfault(p, va, need & (PTE_R | PTE_W | PTE_X)) != 0)
      return 0;
    pte = walk(pt, va, 0);
  }
  if (!pte || !(*pte & PTE_V) || (*pte & need) != need)
    return 0;
  return PTE2PA(*pte);
}

// The kernel sees all RAM at physical addresses, so it copies
// through the physical address of the user page.
static int copyto(pagetable_t pt, uint64 dstva, const void *src, uint64 len, int need)
{
  const char *s = src;
  while (len > 0) {
    uint64 va0 = PGROUNDDOWN(dstva);
    uint64 pa = userpage(pt, va0, need);
    if (!pa)
      return -1;
    uint64 n = PGSIZE - (dstva - va0);
    if (n > len)
      n = len;
    memmove((void *)(pa + (dstva - va0)), s, n);
    len -= n;
    s += n;
    dstva += n;
  }
  return 0;
}

int copyout(pagetable_t pt, uint64 dstva, const void *src, uint64 len)
{
  return copyto(pt, dstva, src, len, PTE_U | PTE_W);
}

// Like copyout but ignores the write permission: exec uses it to load code.
int copyout_raw(pagetable_t pt, uint64 dstva, const void *src, uint64 len)
{
  return copyto(pt, dstva, src, len, PTE_U);
}

int copyin(pagetable_t pt, void *dst, uint64 srcva, uint64 len)
{
  char *d = dst;
  while (len > 0) {
    uint64 va0 = PGROUNDDOWN(srcva);
    uint64 pa = userpage(pt, va0, PTE_U | PTE_R);
    if (!pa)
      return -1;
    uint64 n = PGSIZE - (srcva - va0);
    if (n > len)
      n = len;
    memmove(d, (void *)(pa + (srcva - va0)), n);
    len -= n;
    d += n;
    srcva += n;
  }
  return 0;
}

int copyinstr(pagetable_t pt, char *dst, uint64 srcva, uint64 max)
{
  for (uint64 i = 0; i < max; i++) {
    if (copyin(pt, &dst[i], srcva + i, 1) < 0)
      return -1;
    if (dst[i] == 0)
      return 0;
  }
  return -1;
}
