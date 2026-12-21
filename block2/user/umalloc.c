// malloc and free on top of sbrk (OSTEP ch. 14 and 17).
//
// The free list of Kernighan & Ritchie: a circular list of free blocks,
// sorted by address. malloc takes the first block big enough, starting
// where the last search stopped (next fit), and splits it; free puts the block back and joins it with its neighbors
// (coalescing). Each block starts with a header holding its size.
#include "user.h"

typedef struct header {
  struct header *next;   // next free block
  unsigned long units;   // size of the block, in headers (16 bytes), header included
} Header;

static Header base;      // empty list to start with
static Header *freep;    // where the last search stopped

void free(void *ap)
{
  if (!ap)
    return;
  Header *bp = (Header *)ap - 1, *p;
  for (p = freep; !(bp > p && bp < p->next); p = p->next)
    if (p >= p->next && (bp > p || bp < p->next))
      break;   // the block goes at one end of the list
  if (bp + bp->units == p->next) {   // join with the next block
    bp->units += p->next->units;
    bp->next = p->next->next;
  } else {
    bp->next = p->next;
  }
  if (p + p->units == bp) {          // join with the previous block
    p->units += bp->units;
    p->next = bp->next;
  } else {
    p->next = bp;
  }
  freep = p;
}

// Ask the kernel for more memory: at least 4 KB at a time.
static Header *morecore(unsigned long units)
{
  if (units < 256)
    units = 256;
  char *mem = sbrk(units * sizeof(Header));
  if (mem == (char *)-1)
    return 0;
  Header *h = (Header *)mem;
  h->units = units;
  free(h + 1);
  return freep;
}

void *malloc(unsigned long nbytes)
{
  unsigned long units = (nbytes + sizeof(Header) - 1) / sizeof(Header) + 1;
  Header *prev = freep;
  if (!prev) {
    base.next = freep = prev = &base;
    base.units = 0;
  }
  for (Header *p = prev->next;; prev = p, p = p->next) {
    if (p->units >= units) {
      if (p->units == units) {
        prev->next = p->next;
      } else {                       // split: the tail of the block is handed out
        p->units -= units;
        p += p->units;
        p->units = units;
      }
      freep = prev;
      return p + 1;
    }
    if (p == freep && !(p = morecore(units)))
      return 0;
  }
}
