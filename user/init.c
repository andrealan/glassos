// Il primo processo: avvia la shell e adotta gli orfani.
#include "user.h"

int main(void)
{
  char *argv[] = { "sh", 0 };
  for (;;) {
    int pid = fork();
    if (pid < 0) {
      printf("init: fork fallita\n");
      exit(1);
    }
    if (pid == 0) {
      exec("sh", argv);
      printf("init: exec sh fallita\n");
      exit(1);
    }
    for (;;) {
      int w = wait(0);
      if (w == pid || w < 0)
        break;
    }
    printf("init: la shell è terminata, la riavvio\n");
  }
}
