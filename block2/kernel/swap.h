// Swapping (OSTEP ch. 21-22): the frame table and the replacement policies.
#ifndef GLASSOS_SWAP_H
#define GLASSOS_SWAP_H
#include "types.h"

struct proc;

// Bits 8 and 9 of a PTE are reserved for the operating system (RSW):
// the hardware ignores them. GlassOS uses them for heap pages managed by swap.
//   PTE_TRK + PTE_V   resident, and the page the process is using now ("hot")
//   PTE_TRK, no V     resident, but the next access will fault: a reference
//   PTE_SWAP, no V    in the swap device; the PPN field holds the slot number
#define PTE_TRK   (1L << 8)
#define PTE_SWAP  (1L << 9)

#define NFRAME   256    // maximum frames that "vm frames=N" can give the heap
#define NSWAP    1024   // swap slots of 4 KB: a 4 MB swap device, kept in RAM

// One entry per physical frame holding a heap page.
struct frame {
  struct proc *p;       // owner (0 = free)
  uint64 va;            // virtual address of the page
  uint64 loaded;        // when it was loaded (FIFO, OPT)
  uint64 lastref;       // last reference (LRU)
  int use;              // use bit (clock)
};

// A replacement policy chooses the victim among the frames in use.
struct repl_policy {
  const char *name;
  struct frame *(*pick)(struct proc *faulting);
  int byref;   // how "vm" traces the frames (mem=): 1 from the least to the
               // most recently used, as paging-policy.py does for LRU;
               // 0 in load order, as it does for the other policies
};

extern struct frame frames[NFRAME];
extern uint64 refclock;   // counts references: the "time" of LRU and FIFO
extern struct repl_policy fifo_repl, lru_repl, opt_repl, clock_repl, random_repl;
uint64 repl_rand(void);
void repl_seed(uint64 s);

#endif
