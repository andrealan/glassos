// The boot sequence. Each component prints a "[boot]" line with the
// OSTEP chapter it implements (see docs/internals-block1.md).
#include "defs.h"
#include "proc.h"

extern char __text_end[], __rodata_start[], __rodata_end[], __data_start[], __data_end[];
extern char __bss_start[], __bss_end[], end[];

static void imageinfo(void)
{
  uint64 start = 0x80200000UL;
  bootlog("kernel", "-", "image 0x%lx-0x%lx, %lu KB: text %lu, rodata %lu, data %lu, bss %lu KB",
          start, (uint64)end, ((uint64)end - start) / 1024,
          ((uint64)__text_end - start + 1023) / 1024,
          ((uint64)__rodata_end - (uint64)__rodata_start + 1023) / 1024,
          ((uint64)__data_end - (uint64)__data_start + 1023) / 1024,
          ((uint64)__bss_end - (uint64)__bss_start) / 1024);
  bootlog("kernel", "ch. 6", "S-mode, .bss cleared, boot stack stack0 (16 KB)");
}

// OpenSBI jumps to _entry with a0 = hart id and a1 = device tree;
// entry.S leaves both registers untouched, so they arrive here.
void main(uint64 hartid, uint64 dtb)
{
  kprintf("\nGlassOS - a glass-box operating system for OSTEP\n");
  sbiinit(hartid, dtb);
  imageinfo();
  uartinit();
  kinit();
  kvminit();
  swapinit();
  tlbinit();
  seginit();
  procinit();
  sched_init();
  trapinit();
  timerinit();
  progsinit();
  userinit();
  bootlog("sched", "ch. 6-7", "scheduler loop: interrupts on only when idle");
  scheduler();
}
