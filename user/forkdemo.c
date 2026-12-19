// forkdemo: fork() e wait() come nel capitolo 5 di OSTEP (p2.c).
#include "user.h"

int main(void)
{
  printf("ciao, sono il padre (pid:%d)\n", getpid());
  int rc = fork();
  if (rc < 0) {
    printf("fork fallita\n");
    exit(1);
  } else if (rc == 0) {
    printf("ciao, sono il figlio (pid:%d)\n", getpid());
  } else {
    int rc_wait = wait(0);
    printf("sono il padre di %d (rc_wait:%d) (pid:%d)\n", rc, rc_wait, getpid());
  }
  exit(0);
}
