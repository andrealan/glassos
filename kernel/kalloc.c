// Physical memory allocator for 4 KB pages, using a free list
// (OSTEP ch. 17). In block 2 it will become pluggable and observable.
#include "defs.h"
#include "riscv.h"

extern char end[];   // end of the kernel, from the linker script

struct run {
  struct run *next;
};

static struct run *freelist;
int nfreepages;

void kfree(void *pa)
{
  if ((uint64)pa % PGSIZE || (char *)pa < end || (uint64)pa >= PHYSTOP)
    panic("kfree");
  struct run *r = pa;
  r->next = freelist;
  freelist = r;
  nfreepages++;
}

void kinit(void)
{
  for (uint64 p = PGROUNDUP((uint64)end); p + PGSIZE <= PHYSTOP; p += PGSIZE)
    kfree((void *)p);
  bootlog("kalloc", "ch. 17", "free list 0x%lx-0x%lx: %d pages of 4 KB (%d MB)",
          PGROUNDUP((uint64)end), PHYSTOP, nfreepages, nfreepages / 256);
}

// Return a zeroed page, or 0 if memory has run out.
void *kalloc(void)
{
  struct run *r = freelist;
  if (r) {
    freelist = r->next;
    nfreepages--;
    memset(r, 0, PGSIZE);
  }
  return r;
}
