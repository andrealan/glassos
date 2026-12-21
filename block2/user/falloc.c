// falloc: a free-list allocator (OSTEP ch. 17), working on real memory,
// with the options and the output of the homework's malloc.py.
//
//   falloc [-S size] [-b base] [-H header] [-a align] [-p BEST|WORST|FIRST]
//          [-l ADDRSORT|SIZESORT+|SIZESORT-|INSERT-FRONT|INSERT-BACK] [-C]
//          -A +10,-0,+20,...              the operations, as malloc.py -A
//      or  -n ops [-r range] [-P percent] [-s seed]   random operations
//
// The heap is S units of 16 bytes taken with sbrk. The free list lives
// inside the free memory, as in OSTEP 17.2: each free chunk starts with a
// node { size, next }. With a header (-H > 0) each allocated chunk starts
// with a header { size, magic } (Figure 17.2) in its first H units; without one, the sizes are
// kept in a table, as malloc.py does. Addresses are printed as base +
// offset in units, so the output can be compared with
//   ./malloc.py -S size -b base -H header ... -A ... -c
#include "user.h"

#define UNIT   16              // bytes per unit: room for a free-list node
#define MAGIC  1234567         // the magic number of the book's header
#define MAXOPS 512

struct node {                  // at the start of every free chunk
  long size;                   // in units
  struct node *next;
};

struct header {                // at the start of an allocated chunk (-H > 0)
  long size;
  long magic;
};

enum { BEST, WORST, FIRST };
enum { ADDRSORT, SIZESORTUP, SIZESORTDOWN, INSERTFRONT, INSERTBACK };
static const char *pname[] = { "BEST", "WORST", "FIRST" };
static const char *lname[] = { "ADDRSORT", "SIZESORT+", "SIZESORT-", "INSERT-FRONT", "INSERT-BACK" };

static char *mem;              // the heap: S units
static long S = 100, base = 1000, H = 0, align = -1;
static int policy = BEST, order = ADDRSORT, coalesce = 0;
static struct node *head;      // the free list
static long *sizemap;          // without headers: size of the chunk at each unit (0 = none)

static long unitof(void *p) { return ((char *)p - mem) / UNIT; }
static void *at(long u) { return mem + u * UNIT; }

// ---- the allocator ----

// Returns the offset (in units) of the chunk, or -1. *count: elements searched.
static long falloc(long size, int *count)
{
  if (align != -1 && size % align)
    size += align - size % align;
  size += H;
  struct node *best = 0, **bestlink = 0;
  long bestsize = policy == BEST ? S + 1 : -1;
  *count = 0;
  for (struct node **l = &head; *l; l = &(*l)->next) {
    struct node *n = *l;
    (*count)++;
    if (n->size >= size && ((policy == BEST && n->size < bestsize) ||
                            (policy == WORST && n->size > bestsize) || policy == FIRST)) {
      best = n;
      bestlink = l;
      bestsize = n->size;
      if (policy == FIRST)
        break;
    }
  }
  if (!best)
    return -1;
  long addr = unitof(best);
  if (bestsize > size) {   // split: the rest stays in the list, in the same place
    struct node *rest = at(addr + size);
    rest->next = best->next;   // the node moves: best and rest may overlap
    rest->size = bestsize - size;
    *bestlink = rest;
  } else {                 // perfect fit: the chunk leaves the list
    *bestlink = best->next;
  }
  if (H > 0) {
    struct header *h = at(addr);
    h->size = size;
    h->magic = MAGIC;
  } else {
    sizemap[addr] = size;
  }
  // The program writes its data in the chunk: a pattern, checked by free.
  for (long u = addr + H; u < addr + size; u++)
    memset(at(u), 0xa5, UNIT);
  return addr;
}

// Stable sort of the free list (malloc.py sorts with Python's stable sort).
static long key(struct node *n) { return order == ADDRSORT ? unitof(n) : n->size; }
static void sortlist(void)
{
  struct node *sorted = 0;
  while (head) {
    struct node *n = head;
    head = head->next;
    struct node **l = &sorted;
    if (order == SIZESORTDOWN)
      while (*l && key(*l) >= key(n))
        l = &(*l)->next;
    else
      while (*l && key(*l) <= key(n))
        l = &(*l)->next;
    n->next = *l;
    *l = n;
  }
  head = sorted;
}

static int ffree(long addr)
{
  if (addr < 0 || addr >= S)
    return -1;
  long size;
  if (H > 0) {
    struct header *h = at(addr);
    if (h->magic != MAGIC)
      return -1;   // not a chunk we gave out (or freed already)
    size = h->size;
    h->magic = 0;
  } else {
    if (!sizemap[addr])
      return -1;
    size = sizemap[addr];
    sizemap[addr] = 0;
  }
  for (long u = addr + H; u < addr + size; u++) {
    unsigned char *c = at(u);
    for (int i = 0; i < UNIT; i++)
      if (c[i] != 0xa5) {
        printf("falloc: chunk at %ld was overwritten!\n", base + addr);
        exit(1);
      }
  }
  struct node *n = at(addr);
  n->size = size;
  if (order == INSERTFRONT || !head) {
    n->next = head;
    head = n;
  } else {
    struct node *l = head;
    while (l->next)
      l = l->next;
    l->next = n;
    n->next = 0;
    if (order != INSERTBACK)
      sortlist();
  }
  // Coalescing, as malloc.py does it: neighbours in the list that are also
  // neighbours in memory become one chunk.
  if (coalesce)
    for (struct node *c = head; c && c->next;) {
      if (unitof(c->next) == unitof(c) + c->size) {
        c->size += c->next->size;
        c->next = c->next->next;
      } else {
        c = c->next;
      }
    }
  return 0;
}

static void dump(void)
{
  int n = 0;
  for (struct node *e = head; e; e = e->next)
    n++;
  printf("Free List [ Size %d ]: ", n);
  for (struct node *e = head; e; e = e->next)
    printf("[ addr:%ld sz:%ld ]", base + unitof(e), e->size);
  printf("\n");
}

// ---- the driver ----

static unsigned long rstate = 1;
static unsigned long rnd(void)
{
  rstate ^= rstate << 13;
  rstate ^= rstate >> 7;
  rstate ^= rstate << 17;
  return rstate;
}

static int lookup(const char *s, const char **names, int n)
{
  for (int i = 0; i < n; i++)
    if (strcmp(s, names[i]) == 0)
      return i;
  printf("falloc: unknown value '%s'\n", s);
  exit(1);
}

int main(int argc, char **argv)
{
  char *ops = 0;
  long nops = 0, range = 10, pct = 50;
  for (int i = 1; i < argc; i++) {
    char *o = argv[i], *v = i + 1 < argc ? argv[i + 1] : "";
    if (strcmp(o, "-C") == 0) { coalesce = 1; continue; }
    if (o[0] != '-' || !o[1] || o[2] || i + 1 >= argc) {
      printf("usage: falloc [-S size] [-b base] [-H header] [-a align] [-p BEST|WORST|FIRST]\n"
             "  [-l ADDRSORT|SIZESORT+|SIZESORT-|INSERT-FRONT|INSERT-BACK] [-C]\n"
             "  -A +10,-0,...  or  -n ops [-r range] [-P percent] [-s seed]\n");
      exit(1);
    }
    i++;
    switch (o[1]) {
    case 'S': S = atoi(v); break;
    case 'b': base = atoi(v); break;
    case 'H': H = atoi(v); break;
    case 'a': align = atoi(v); break;
    case 'p': policy = lookup(v, pname, 3); break;
    case 'l': order = lookup(v, lname, 5); break;
    case 'A': ops = v; break;
    case 'n': nops = atoi(v); break;
    case 'r': range = atoi(v); break;
    case 'P': pct = atoi(v); break;
    case 's': rstate = atoi(v) + 1; break;
    }
  }
  if (S < 1 || S > 4096 || H < 0 || H > 8) {
    printf("falloc: -S between 1 and 4096, -H between 0 and 8 units\n");
    exit(1);
  }
  mem = sbrk(S * UNIT);
  sizemap = (long *)sbrk(S * sizeof(long));
  if (mem == (char *)-1 || sizemap == (long *)-1) {
    printf("falloc: sbrk failed\n");
    exit(1);
  }
  memset(sizemap, 0, S * sizeof(long));
  head = (struct node *)mem;
  head->size = S;
  head->next = 0;
  printf("heap of %ld units of %d bytes at 0x%lx, shown from address %ld\n",
         S, UNIT, (unsigned long)mem, base);
  printf("policy %s  listOrder %s  coalesce %s  headerSize %ld  alignment %ld\n\n",
         pname[policy], lname[order], coalesce ? "True" : "False", H, align);

  static long ptr[MAXOPS];
  int c = 0, nok = 0, fails = 0, searched = 0;
  if (ops) {   // -A: the same output as malloc.py -A ... -c
    for (char *s = ops; *s;) {
      char op = *s++;
      long v = 0;
      while (*s >= '0' && *s <= '9')
        v = v * 10 + (*s++ - '0');
      if (*s == ',')
        s++;
      if (op == '+' && c < MAXOPS) {
        int cnt;
        long a = falloc(v, &cnt);
        ptr[c] = a;
        nok += a >= 0;
        printf("ptr[%d] = Alloc(%ld) returned %ld (searched %d elements)\n", c, v,
               a >= 0 ? base + a : -1, cnt);
        c++;
      } else if (op == '-') {
        if (v >= nok) {
          printf("Invalid Free: Skipping\n");
          continue;
        }
        printf("Free(ptr[%ld])\nreturned %d\n", v, ffree(ptr[v]));
      } else {
        printf("falloc: bad operation '%c': +SIZE or -INDEX\n", op);
        exit(1);
      }
      dump();
      printf("\n");
    }
    printf("Same operations in OSTEP (vm-freespace):\n  ./malloc.py -S %ld -b %ld -H %ld -a %ld -p %s -l %s%s -A %s -c\n",
           S, base, H, align, pname[policy], lname[order], coalesce ? " -C" : "", ops);
    exit(0);
  }
  // Random operations: our own generator, so not the same as malloc.py -s.
  static int live[MAXOPS];
  int nlive = 0, nalloc = 0;
  for (long j = 0; j < nops;) {
    if ((long)(rnd() % 100) < pct) {
      long size = rnd() % range + 1;
      int cnt;
      long a = falloc(size, &cnt);
      searched += cnt;
      nalloc++;
      if (a >= 0 && nlive < MAXOPS) {
        ptr[c] = a;
        live[nlive++] = c;
      } else if (a < 0) {
        fails++;
      }
      if (nops <= 20)
        printf("ptr[%d] = Alloc(%ld) returned %ld (searched %d elements)\n", c, size,
               a >= 0 ? base + a + H : -1, cnt);
      c = (c + 1) % MAXOPS;
      j++;
    } else if (nlive) {
      int d = rnd() % nlive;
      int rc = ffree(ptr[live[d]]);
      if (nops <= 20)
        printf("Free(ptr[%d])\nreturned %d\n", live[d], rc);
      live[d] = live[--nlive];
      j++;
    } else {
      continue;
    }
    if (nops <= 20) {
      dump();
      printf("\n");
    }
  }
  int n = 0;
  long freeu = 0, largest = 0;
  for (struct node *e = head; e; e = e->next) {
    n++;
    freeu += e->size;
    if (e->size > largest)
      largest = e->size;
  }
  printf("%ld operations: %d allocations, %d failed; %d elements searched (%d per allocation)\n",
         nops, nalloc, fails, searched, nalloc ? searched / nalloc : 0);
  printf("free list: %d chunks, %ld units free, the largest %ld\n", n, freeu, largest);
  exit(0);
}
