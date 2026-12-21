// A buddy allocator (OSTEP ch. 17.4): the lab docs/lab-buddy.md.
//
// The arena (64 KB) is a block of order 16. A request for n bytes gets a
// block of order k, the smallest with 2^k >= n: if there is no free block of
// order k, a larger one is split in two halves, the two "buddies", again and
// again. When a block is freed, if its buddy is free too the two become one
// block of the order above, again and again.
//
// The data structures are ready; balloc and bfree are the lab.
#include "user.h"
#include "buddy.h"

#define NBLK (1 << (BMAXORDER - BMINORDER))   // blocks of 32 bytes: 2048

// The free blocks of each order form a doubly linked list. The list lives
// inside the free blocks themselves, as in malloc (a block has at least 32
// bytes: room for two pointers).
struct fblock {
  struct fblock *next, *prev;
};

static char *base;                            // the arena
static struct fblock *freelist[BMAXORDER + 1];

// For each 32-byte piece of the arena, if a block starts there: its order
// (0 = no block starts here) and whether it is allocated.
static unsigned char ord[NBLK], used[NBLK];

static long off(void *p) { return (char *)p - base; }
__attribute__((unused)) static void *at(long o) { return base + o; }
static int idx(long o) { return o >> BMINORDER; }

// Records that a block of order k, allocated or free, starts at p.
static void mark(void *p, int k, int isused)
{
  ord[idx(off(p))] = k;
  used[idx(off(p))] = isused;
}

// No block starts at p any more (it has become part of a larger one).
__attribute__((unused)) static void unmark(void *p)
{
  ord[idx(off(p))] = 0;
  used[idx(off(p))] = 0;
}

// Adds the block p of order k to its free list, and marks it free.
static void push(int k, void *p)
{
  struct fblock *b = p;
  b->prev = 0;
  b->next = freelist[k];
  if (b->next)
    b->next->prev = b;
  freelist[k] = b;
  mark(p, k, 0);
}

// Removes the block p, which must be in the list of order k.
static void listdel(int k, void *p)
{
  struct fblock *b = p;
  if (b->prev)
    b->prev->next = b->next;
  else
    freelist[k] = b->next;
  if (b->next)
    b->next->prev = b->prev;
}

// Takes the first block of the list of order k; 0 if it is empty.
__attribute__((unused)) static void *pop(int k)
{
  struct fblock *b = freelist[k];
  if (b)
    listdel(k, b);
  return b;
}

void binit(void *mem)
{
  base = mem;
  memset(ord, 0, sizeof(ord));
  memset(used, 0, sizeof(used));
  for (int k = 0; k <= BMAXORDER; k++)
    freelist[k] = 0;
  push(BMAXORDER, base);
}

// ---- The lab: balloc and bfree ----

void *balloc(unsigned long n)
{
  // TODO (exercise 1): find k, the smallest order with 2^k >= n (at least
  // BMINORDER; 0 if n is 0 or larger than the arena). Take a free block of
  // order k or, if there is none, of the smallest order above that has one,
  // and split it: at each step the upper half goes to the free list of the
  // order below. Mark the block you return as allocated.
  (void)n;
  return 0;
}

void bfree(void *p)
{
  // TODO (exercise 2): if p is not the start of an allocated block, do
  // nothing. Otherwise, while the buddy of the block is free and has the
  // same order, take it out of its list and join the two; then put the
  // result in the free list of its order.
  (void)p;
}

// ---- Ready-made: for the tests and to look inside ----

int border(void *p)
{
  long o = off(p);
  if (o < 0 || o >= (1L << BMAXORDER) || o % (1 << BMINORDER))
    return -1;
  int i = idx(o);
  return ord[i] && used[i] ? ord[i] : -1;
}

int bfreecount(int k)
{
  int n = 0;
  for (struct fblock *b = freelist[k]; b; b = b->next)
    n++;
  return n;
}

long boffset(void *p)
{
  return off(p);
}

static void size(int k)
{
  if (k >= 10)
    printf("%d KB", 1 << (k - 10));
  else
    printf("%d B", 1 << k);
}

void bdump(void)
{
  printf("blocks:");
  int n = 0;
  for (long o = 0; o < (1L << BMAXORDER);) {
    int k = ord[idx(o)];
    if (!k) {
      printf(" [broken: no block starts at offset %ld]", o);
      break;
    }
    if (n++ % 6 == 0)
      printf("\n ");
    printf(" [%ld ", o);
    size(k);
    printf(" %s]", used[idx(o)] ? "used" : "free");
    o += 1L << k;
  }
  printf("\nfree lists:");
  for (int k = BMINORDER; k <= BMAXORDER; k++)
    if (freelist[k]) {
      printf(" ");
      size(k);
      printf(" x%d", bfreecount(k));
    }
  printf("\n");
}
