// Base and bounds and segmentation (OSTEP ch. 15-16): kernel/seg.c.
#ifndef GLASSOS_SEG_H
#define GLASSOS_SEG_H
#include "types.h"

// A segment: the virtual range [vstart, vend), mapped onto contiguous
// physical memory. For a segment that grows positive, base is the physical
// address of vstart; for the stack, which grows negative, base is the
// physical address of vend (the top), as in OSTEP Figure 16.4.
struct seg {
  uint64 vstart, vend;
  uint64 base;
  int grows;    // +1 or -1
  int perm;     // PTE_R, PTE_W, PTE_X
};

#define SEG_CODE   0
#define SEG_HEAP   1
#define SEG_STACK  2

// The segment table of a process: what the MMU of ch. 16 would hold.
struct segtab {
  int mode;            // SEG_OFF (ordinary paging), SEG_BB, SEG_ON
  int nseg;
  struct seg s[3];
};

#endif
