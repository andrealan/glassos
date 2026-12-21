// buddytest: checks the lab "a buddy allocator" (docs/lab-buddy.md).
//   buddytest        the tests
//   buddytest show   the example of OSTEP 17.4 step by step, with bdump
//   buddytest frag   internal and external fragmentation
// It builds and runs before the lab is done: balloc returns 0 and the tests
// fail, without crashing.
#include "user.h"
#include "buddy.h"

#define ARENA (1L << BMAXORDER)

static int nok, nfail;
static char *arena;

static void check(int ok, const char *what)
{
  printf("  %s  %s\n", ok ? "OK  " : "FAIL", what);
  if (ok) nok++; else nfail++;
}

static unsigned long rstate = 12345;
static unsigned long rnd(void)
{
  rstate ^= rstate << 13;
  rstate ^= rstate >> 7;
  rstate ^= rstate << 17;
  return rstate;
}

// Only the whole arena is free: everything was given back and joined.
static int whole(void)
{
  for (int k = BMINORDER; k < BMAXORDER; k++)
    if (bfreecount(k))
      return 0;
  return bfreecount(BMAXORDER) == 1;
}

static void test_example(void)
{
  printf("[1] the example of OSTEP 17.4: 7 KB from 64 KB\n");
  binit(arena);
  char *p = balloc(7 * 1024);
  check(p && boffset(p) == 0 && border(p) == 13, "balloc(7 KB) returns the block of 8 KB at offset 0");
  check(bfreecount(13) == 1 && bfreecount(14) == 1 && bfreecount(15) == 1 && bfreecount(16) == 0,
        "free: one block of 8 KB, one of 16 KB, one of 32 KB");
  char *q = balloc(1);
  check(q && boffset(q) == 8192 && border(q) == BMINORDER,
        "balloc(1) splits the 8 KB block down to 32 bytes, at offset 8192");
  if (q) bfree(q);
  if (p) bfree(p);
  check(whole(), "after the two frees the arena is a single block of 64 KB again");
}

static void test_buddies(void)
{
  printf("[2] a block joins its buddy only when the buddy is free\n");
  binit(arena);
  char *a = balloc(32), *b = balloc(32);
  check(a && b && (boffset(a) ^ boffset(b)) == 32, "two blocks of 32 bytes are buddies: their offsets differ only in bit 5");
  if (a) bfree(a);
  check(bfreecount(BMINORDER) == 1 && bfreecount(BMAXORDER) == 0, "freeing one: its buddy is in use, no join");
  if (b) bfree(b);
  check(whole(), "freeing the other: the joins go up to 64 KB");
  char *c = balloc(64);
  if (c) {
    bfree(c + 32);   // not the start of a block
    bfree(c + 64);   // a free block, not an allocated one
  }
  check(c && border(c) == 6 && bfreecount(6) == 1, "bfree of an address that is not an allocated block does nothing");
  if (c) bfree(c);
  check(whole(), "and the arena is whole again");
}

static void test_limits(void)
{
  printf("[3] limits\n");
  binit(arena);
  check(balloc(0) == 0, "balloc(0) returns 0");
  check(balloc(ARENA + 1) == 0, "balloc(64 KB + 1) returns 0");
  char *p = balloc(ARENA);
  check(p && border(p) == BMAXORDER, "balloc(64 KB) returns the whole arena");
  check(balloc(1) == 0, "then even balloc(1) fails");
  if (p) bfree(p);
  int n = 0;
  static char *small[(1 << (BMAXORDER - BMINORDER)) + 1];
  while (n < (int)(sizeof(small) / sizeof(small[0])) && (small[n] = balloc(1)))
    n++;
  check(n == 1 << (BMAXORDER - BMINORDER), "exactly 2048 blocks of 32 bytes fit");
  for (int i = 0; i < n; i++)
    bfree(small[i]);
  check(whole(), "freed in any order, they join back into 64 KB");
}

#define NLIVE 64
static void test_random(void)
{
  printf("[4] 2000 random operations\n");
  binit(arena);
  char *live[NLIVE];
  unsigned long size[NLIVE];
  int aligned = 1, intact = 1, fits = 1, allocs = 0;
  for (int i = 0; i < NLIVE; i++)
    live[i] = 0;
  for (int op = 0; op < 2000; op++) {
    int i = rnd() % NLIVE;
    if (live[i]) {                      // free it, checking its content first
      for (unsigned long j = 0; j < size[i]; j++)
        if (live[i][j] != (char)(i + j))
          intact = 0;
      bfree(live[i]);
      live[i] = 0;
    } else {
      size[i] = rnd() % 3000 + 1;
      char *p = balloc(size[i]);
      if (!p)
        continue;
      allocs++;
      int k = border(p);
      if (k < 0 || (1UL << k) < size[i] || (k > BMINORDER && (1UL << (k - 1)) >= size[i]))
        fits = 0;                       // not the smallest block that fits
      if (k < 0 || boffset(p) % (1L << k))
        aligned = 0;                    // a block of 2^k starts at a multiple of 2^k
      for (unsigned long j = 0; j < size[i]; j++)
        p[j] = (char)(i + j);
      live[i] = p;
    }
  }
  for (int i = 0; i < NLIVE; i++)
    if (live[i]) {
      for (unsigned long j = 0; j < size[i]; j++)
        if (live[i][j] != (char)(i + j))
          intact = 0;
      bfree(live[i]);
    }
  check(allocs > 500, "most allocations succeed");
  check(fits, "each block is the smallest power of two that holds the request");
  check(aligned, "each block of 2^k bytes starts at a multiple of 2^k");
  check(intact, "no block was overwritten by another one or by the free lists");
  check(whole(), "at the end the arena is a single block of 64 KB");
}

static void show(void)
{
  binit(arena);
  printf("binit:\n");
  bdump();
  char *p = balloc(7 * 1024);
  printf("\nballoc(7 KB) = offset %ld:\n", p ? boffset(p) : -1);
  bdump();
  char *q = balloc(3000);
  printf("\nballoc(3000) = offset %ld:\n", q ? boffset(q) : -1);
  bdump();
  if (p) bfree(p);
  printf("\nbfree(the 7 KB block):\n");
  bdump();
  if (q) bfree(q);
  printf("\nbfree(the 3000-byte block):\n");
  bdump();
}

static void frag(void)
{
  // Internal: random requests until the arena is full.
  binit(arena);
  long asked = 0, given = 0;
  int n = 0;
  for (;;) {
    unsigned long sz = rnd() % 2048 + 1;
    char *p = balloc(sz);
    if (!p)
      break;
    asked += sz;
    given += 1L << border(p);
    n++;
  }
  if (n)
    printf("internal fragmentation: %d blocks, %ld bytes asked, %ld given: %ld%% wasted inside the blocks\n",
           n, asked, given, (given - asked) * 100 / given);
  // External: 2048 blocks of 32 bytes, then free one in two.
  binit(arena);
  static char *small[1 << (BMAXORDER - BMINORDER)];
  int m = 0;
  while (m < (int)(sizeof(small) / sizeof(small[0])) && (small[m] = balloc(32)))
    m++;
  for (int i = 0; i < m; i += 2)
    bfree(small[i]);
  printf("external fragmentation: %d blocks of 32 bytes, one in two freed: %d KB free, "
         "and balloc(64) returns %s\n", m, m / 2 * 32 / 1024, balloc(64) ? "a block" : "0");
}

int main(int argc, char **argv)
{
  arena = sbrk(ARENA);
  if (arena == (char *)-1) {
    printf("buddytest: sbrk failed\n");
    exit(1);
  }
  if (argc == 2 && strcmp(argv[1], "show") == 0) {
    show();
    exit(0);
  }
  if (argc == 2 && strcmp(argv[1], "frag") == 0) {
    frag();
    exit(0);
  }
  test_example();
  test_buddies();
  test_limits();
  test_random();
  printf("buddytest: %d OK, %d FAIL\n", nok, nfail);
  exit(0);
}
