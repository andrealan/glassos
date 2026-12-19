// Allocatore della memoria fisica a pagine da 4 KB, con una free list
// (OSTEP cap. 17). Nel blocco 2 diventerà intercambiabile e osservabile.
#include "defs.h"
#include "riscv.h"

extern char end[];   // fine del kernel, dal linker script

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
}

// Restituisce una pagina azzerata, o 0 se la memoria è finita.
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
