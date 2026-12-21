// The first process: starts the shell and adopts orphans.
#include "user.h"

int main(void)
{
  char *argv[] = { "sh", 0 };
  for (;;) {
    int pid = fork();
    if (pid < 0) {
      printf("init: fork failed\n");
      exit(1);
    }
    if (pid == 0) {
      exec("sh", argv);
      printf("init: exec sh failed\n");
      exit(1);
    }
    for (;;) {
      int w = wait(0);
      if (w == pid || w < 0)
        break;
    }
    printf("init: the shell exited, restarting it\n");
  }
}
