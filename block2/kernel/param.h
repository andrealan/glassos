// System constants. Change them here and rebuild.
#ifndef GLASSOS_PARAM_H
#define GLASSOS_PARAM_H

#define NPROC         32           // maximum number of processes
#define KSTACK_SIZE   8192         // kernel stack per process
#define PGSIZE        4096
#define PHYSTOP       0x88000000UL // end of RAM (QEMU -m 128M)
#define UART0         0x10000000UL // 16550 UART of the "virt" machine

// User address space: the second gigabyte (index 1 of the Sv39 root
// table). The kernel uses indexes 0 (devices) and 2 (RAM).
#define USER_BASE     0x40000000UL
#define USER_TOP      0x80000000UL
#define USTACK_PAGES  4            // user stack; below it, an unmapped guard page

#define TIMEBASE      10000000UL   // QEMU virt timer frequency (10 MHz)
#define TICK_HZ       100          // 1 tick = 10 ms
#define MAXARG        16
#define MAXLEVELS     8            // maximum number of MLFQ queues
#define NFUTURE       128          // page references a process can declare for OPT

#endif
