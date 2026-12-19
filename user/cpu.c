// cpu STRINGA [N]: il programma del capitolo 2 di OSTEP.
// Consuma CPU per circa un secondo e stampa la stringa, N volte.
// Lanciane tre insieme: la CPU viene "virtualizzata" tra loro.
#include "user.h"

int main(int argc, char **argv)
{
  if (argc < 2) {
    printf("uso: cpu <stringa> [ripetizioni]\n");
    exit(1);
  }
  int n = argc > 2 ? atoi(argv[2]) : 5;
  for (int i = 0; i < n; i++) {
    long t0 = uptime();
    while (uptime() - t0 < 100)   // 100 tick = 1 secondo
      ;
    printf("%s\n", argv[1]);
  }
  exit(0);
}
