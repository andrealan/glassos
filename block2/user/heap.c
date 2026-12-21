// heap KB [TOUCH]: grows the heap by KB kilobytes with sbrk, then writes one
// byte every 4 KB in the first TOUCH kilobytes (all of them by default).
// Finally it prints its own map: compare "vm lazy=0" and "vm lazy=1".
#include "user.h"

int main(int argc, char **argv)
{
  if (argc < 2) {
    printf("usage: heap KB [TOUCH]\n");
    exit(1);
  }
  long n = atol(argv[1]) * 1024, touch = argc > 2 ? atol(argv[2]) * 1024 : n;
  char *a = sbrk(n);
  if (a == (char *)-1) {
    printf("heap: sbrk(%ld) failed\n", n);
    exit(1);
  }
  printf("sbrk(%ld): heap 0x%lx-0x%lx\n", n, (unsigned long)a, (unsigned long)(a + n));
  for (long i = 0; i < touch && i < n; i += 4096)
    a[i] = 1;
  printf("touched %ld KB\n", (touch < n ? touch : n) / 1024);
  vmmap(0);
  exit(0);
}
