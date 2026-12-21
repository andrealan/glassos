// refs: touches pages of the heap in a given order, to study page
// replacement (OSTEP ch. 22) with "vm frames=N replace=...".
//   refs 0,1,2,0,1,3,0,3,1,2,1    the pages, as paging-policy.py -a
//   refs loop N R                  pages 0, 1, ..., N-1, repeated R times
// The kernel sees one reference each time the program moves to a different
// page, so repeated pages in a row are merged into one. The list is also
// given to the kernel (SC_FUTURE), the "oracle" that the OPT policy needs.
#include "user.h"

#define MAXREFS 128

int main(int argc, char **argv)
{
  static int ref[MAXREFS];
  int n = 0, merged = 0;
  if (argc == 4 && strcmp(argv[1], "loop") == 0) {
    int pages = atoi(argv[2]), rounds = atoi(argv[3]);
    for (int r = 0; r < rounds; r++)
      for (int i = 0; i < pages && n < MAXREFS; i++)
        ref[n++] = i;
  } else if (argc == 2) {
    for (char *s = argv[1]; *s && n < MAXREFS;) {
      int page = atoi(s);
      if (n > 0 && ref[n - 1] == page)
        merged++;
      else
        ref[n++] = page;
      while (*s && *s != ',')
        s++;
      if (*s == ',')
        s++;
    }
  } else {
    printf("usage: refs 0,1,2,... | refs loop N R\n");
    exit(1);
  }
  int maxpage = 0;
  for (int i = 0; i < n; i++)
    if (ref[i] > maxpage)
      maxpage = ref[i];
  if (merged)
    printf("refs: %d repeated references merged with the previous one\n", merged);

  char *heap = sbrk((long)(maxpage + 1) * 4096);
  if (heap == (char *)-1) {
    printf("refs: sbrk failed\n");
    exit(1);
  }
  sysctl(SC_FUTURE, (long)ref, n);
  for (int i = 0; i < n; i++)
    heap[(long)ref[i] * 4096] += 1;   // read and write a byte of the page
  sysctl(SC_VMSTAT, getpid(), 0);
  exit(0);
}
