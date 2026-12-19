#include "defs.h"
#include "proc.h"

void main(void)
{
  kprintf("\nGlassOS - un sistema operativo di vetro per OSTEP\n");
  kinit();
  kprintf("memoria: %d pagine libere (%d KB)\n", nfreepages, nfreepages * 4);
  kvminit();
  procinit();
  sched_init();
  trapinit();
  timerinit();
  userinit();
  scheduler();
}
