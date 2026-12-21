// tlb: measures the hit rate of the TLB model (OSTEP ch. 19, and the
// homework of the chapter, which measures the real TLB with tlb.c).
//
//   tlb N [R]              touch one int in each of N pages, R rounds (10)
//   tlb sweep MAX [R]      the same for 1, 2, 4, ... MAX pages: one line each
//   tlb array N SIZE OFF   go through an array of N elements of SIZE bytes
//                          that starts OFF bytes into a page (ch. 19.2)
//
// The kernel counts the TLB misses (sysctl SC_TLBSTAT); the program knows how
// many accesses it made. Each miss costs a walk of the page table: 3 more
// memory accesses in Sv39 (see vtop). The real TLB of QEMU cannot be seen,
// so turn the model on first: "vm tlb=8".
#include "user.h"

#define PAGE 4096

static long misses(void) { return sysctl(SC_TLBSTAT, 0, 0); }

// "x.yy" from a fraction a/b, in hundredths.
static void frac(const char *label, long a, long b, int percent)
{
  long r = b ? (a * (percent ? 10000 : 100) + b / 2) / b : 0;
  printf("%s%ld.%02ld%s", label, r / 100, r % 100, percent ? "%" : "");
}

static void line(long pages, long acc, long miss)
{
  printf("%6ld %9ld %7ld ", pages, acc, miss);
  frac("  ", acc - miss, acc, 1);
  // memory accesses per access: the access itself, plus 3 for each miss
  frac("     ", acc + 3 * miss, acc, 0);
  printf("\n");
}

static void header(void)
{
  printf(" pages  accesses  misses  hit rate  memory accesses per access\n");
}

// One warm-up round (the misses of the first touches are not counted, as in
// the homework), then R rounds over the first n pages.
static void run(volatile int *heap, long n, long rounds)
{
  for (long i = 0; i < n; i++)
    heap[i * (PAGE / sizeof(int))] += 1;
  long m0 = misses();
  for (long r = 0; r < rounds; r++)
    for (long i = 0; i < n; i++)
      heap[i * (PAGE / sizeof(int))] += 1;
  line(n, n * rounds, misses() - m0);
}

static volatile int *grow(long bytes)
{
  char *h = sbrk(bytes);
  if (h == (char *)-1) {
    printf("tlb: sbrk failed\n");
    exit(1);
  }
  return (volatile int *)h;
}

int main(int argc, char **argv)
{
  if (argc < 2) {
    printf("usage: tlb N [R] | tlb sweep MAX [R] | tlb array N SIZE OFF\n");
    exit(1);
  }
  if (misses() < 0) {
    printf("tlb: the TLB model is off: turn it on with \"vm tlb=N\"\n");
    exit(1);
  }
  if (strcmp(argv[1], "array") == 0 && argc == 5) {
    long n = atoi(argv[2]), size = atoi(argv[3]), off = atoi(argv[4]);
    volatile char *a = (volatile char *)grow(off + n * size + PAGE) + off;
    printf("array of %ld elements of %ld bytes, from byte %ld of page 0\n", n, size, off);
    long m0 = misses();
    for (long i = 0; i < n; i++) {
      long m = misses();
      a[i * size] += 1;
      printf("  a[%ld]  page %ld  %s\n", i, (off + i * size) / PAGE,
             misses() > m ? "miss" : "hit");
    }
    header();
    line((off + (n - 1) * size) / PAGE + 1, n, misses() - m0);
    exit(0);
  }
  if (strcmp(argv[1], "sweep") == 0 && argc >= 3) {
    long max = atoi(argv[2]), rounds = argc > 3 ? atoi(argv[3]) : 10;
    volatile int *heap = grow(max * PAGE);
    header();
    for (long n = 1; n <= max; n *= 2)
      run(heap, n, rounds);
    exit(0);
  }
  long n = atoi(argv[1]), rounds = argc > 2 ? atoi(argv[2]) : 10;
  volatile int *heap = grow(n * PAGE);
  header();
  run(heap, n, rounds);
  exit(0);
}
