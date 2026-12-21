// System call numbers, shared by the kernel and user programs.
#ifndef GLASSOS_SYSCALL_H
#define GLASSOS_SYSCALL_H

#define SYS_exit        1
#define SYS_fork        2
#define SYS_wait        3
#define SYS_exec        4
#define SYS_getpid      5
#define SYS_write       6
#define SYS_read        7
#define SYS_sleep       8
#define SYS_uptime      9
#define SYS_yield      10
#define SYS_getruntime 11
#define SYS_sysctl     12
#define SYS_ps         13
#define SYS_halt       14
// 15-19 are free for the labs (docs/lab-syscall.md).
// Block 2: memory (OSTEP ch. 13-23)
#define SYS_sbrk       20
#define SYS_vmmap      21
#define SYS_vtop       22
#define SYS_COUNT      17   // how many system calls exist

// Keys for sysctl(key, a, b): the kernel's "knobs".
#define SC_POLICY   1   // a = policy (SP_*)
#define SC_QUANTUM  2   // a = time quantum in ticks
#define SC_ALLOT    3   // a = MLFQ allotment, in quanta
#define SC_BOOST    4   // a = MLFQ boost period in ticks (0 = never)
#define SC_SEED     5   // a = random number generator seed (lottery)
#define SC_LEVELS   6   // a = number of MLFQ queues
#define SC_TRACE    7   // a = 1 turns the trace on, 0 turns it off
#define SC_GATE     8   // a = 1 holds new processes back, 0 lets them all arrive together
#define SC_HINT     9   // a = pid, b = job length (the SJF/STCF "oracle")
#define SC_TICKETS 10   // a = pid, b = lottery tickets
#define SC_SHOW    11   // print the scheduler configuration
#define SC_STAY    13   // a = 1: MLFQ resets the allotment after I/O (the old, gameable rule)
#define SC_BURST   12   // a = CPU ticks the caller is about to use; returns the final runtime
// Block 2: memory
#define SC_LAZY    14   // a = 1: heap pages are allocated at the first access (page fault)
#define SC_VMSHOW  15   // print the memory configuration
#define SC_FRAMES  16   // a = physical frames for heap pages (0 = no limit, swap off)
#define SC_REPLACE 17   // a = replacement policy (RP_*)
#define SC_DISK    18   // a = ticks for each page-in or page-out
#define SC_VMSTAT  19   // print the swap statistics (a = pid, 0 = whole system)
#define SC_FUTURE  20   // a = int array, b = length: the caller's future page references (OPT)
#define SC_VMSEED  21   // a = seed of the random replacement policy
#define SC_TLB     22   // a = entries of the TLB model (0 = off, at most 64)
#define SC_TLBREPL 23   // a = TLB replacement policy (TP_*)
#define SC_ASID    24   // a = 1: TLB entries tagged with the ASID, no flush on a context switch
#define SC_TLBSTAT 25   // returns the caller's TLB misses
#define SC_SEGMODE 26   // a = SEG_* for the next programs, b = base and bounds address space in KB
#define SC_SEGSHOW 27   // print the segments of pid a (0: the segment memory)
#define SC_XLATE   28   // translate address b of pid a with its base and bounds or segments
#define SC_COMPACT 29   // compact the segment memory; returns the pages moved
#define SC_SEGFIT  30   // a = placement policy of the segment memory (FIT_*)
#define SC_FREEPAGES 31 // returns the free physical pages (kalloc)

// Page replacement policies (OSTEP ch. 22)
#define RP_FIFO    0
#define RP_LRU     1
#define RP_OPT     2
#define RP_CLOCK   3
#define RP_RANDOM  4
#define RP_COUNT   5

// TLB replacement policies (SC_TLBREPL).
#define TP_LRU     0
#define TP_FIFO    1
#define TP_RANDOM  2
#define TP_COUNT   3

// Memory organisation of the next programs (SC_SEGMODE).
#define SEG_OFF    0   // paging
#define SEG_BB     1   // base and bounds
#define SEG_ON     2   // segmentation: code, heap, stack

// Placement policies of the segment memory (SC_SEGFIT).
#define FIT_FIRST  0
#define FIT_BEST   1
#define FIT_WORST  2
#define FIT_NEXT   3
#define FIT_COUNT  4

// Scheduling policies (OSTEP ch. 7, 8, 9)
#define SP_FIFO     0
#define SP_SJF      1
#define SP_STCF     2
#define SP_RR       3
#define SP_MLFQ     4
#define SP_LOTTERY  5
#define SP_COUNT    6

#endif
