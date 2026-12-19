// cpu STRING [N]: the program from chapter 2 of OSTEP.
// Burns CPU for about a second and prints the string, N times.
// Run three at once: the CPU gets "virtualized" among them.
#include "user.h"

int main(int argc, char **argv)
{
  if (argc < 2) {
    printf("usage: cpu <string> [count]\n");
    exit(1);
  }
  int n = argc > 2 ? atoi(argv[2]) : 5;
  for (int i = 0; i < n; i++) {
    long t0 = uptime();
    while (uptime() - t0 < 100)   // 100 ticks = 1 second
      ;
    printf("%s\n", argv[1]);
  }
  exit(0);
}
