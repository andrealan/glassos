#include "defs.h"
#include "proc.h"

void main(void)
{
  kprintf("\nGlassOS - a glass-box operating system for OSTEP\n");
  kinit();
  kprintf("memory: %d free pages (%d KB)\n", nfreepages, nfreepages * 4);
  kvminit();
  procinit();
  sched_init();
  trapinit();
  timerinit();
  userinit();
  scheduler();
}
