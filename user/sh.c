// La shell di GlassOS.
//
//   job 30 & job 20 & job 10      lancia tre job che arrivano nello stesso tick
//   t=300 job 30 & job 30         t=N assegna N biglietti (lottery)
//   sched mlfq q=2 allot=2 boost=50
//   trace on | trace off | ps | help | halt
#include "user.h"

#define MAXCMD 8
#define MAXTOK 16

static const char *polnames[SP_COUNT] = { "fifo", "sjf", "stcf", "rr", "mlfq", "lottery" };

static int tokenize(char *s, char **tok, int max)
{
  int n = 0;
  while (*s) {
    while (*s == ' ' || *s == '\t')
      *s++ = 0;
    if (!*s)
      break;
    if (n < max - 1)
      tok[n++] = s;
    while (*s && *s != ' ' && *s != '\t')
      s++;
  }
  tok[n] = 0;
  return n;
}

// L'"oracolo" di SJF/STCF: la durata dei job è scritta nei loro argomenti.
static long oracle_len(int argc, char **argv)
{
  if (strcmp(argv[0], "job") == 0 && argc >= 2)
    return atoi(argv[1]);
  if (strcmp(argv[0], "iojob") == 0 && argc >= 4)
    return (long)atoi(argv[1]) * atoi(argv[3]);
  return 0;
}

static void help(void)
{
  printf("comandi interni:\n"
         "  sched [fifo|sjf|stcf|rr|mlfq|lottery] [q=N] [allot=N] [boost=N] [levels=N] [stay=0|1] [seed=N]\n"
         "  trace on|off     righe '@ ...' con gli eventi del kernel (per tools/gantt.py)\n"
         "  ps               tabella dei processi\n"
         "  echo TESTO       stampa TESTO\n"
         "  halt             spegne la macchina\n"
         "programmi:\n"
         "  job N            usa N tick di CPU (1 tick = 10 ms)\n"
         "  iojob C I R      R volte: C tick di CPU, poi I tick di I/O\n"
         "  cpu STR [N]      OSTEP cap. 2: stampa STR ogni secondo, N volte\n"
         "  forkdemo         OSTEP cap. 5: fork e wait\n"
         "  A & B & C        lancia A, B e C insieme (arrivano nello stesso tick)\n"
         "  t=N prog ...     dà N biglietti della lotteria a prog\n");
}

static void cmd_sched(int argc, char **argv)
{
  if (argc == 1) {
    sysctl(SC_SHOW, 0, 0);
    return;
  }
  int which = -1;
  for (int i = 0; i < SP_COUNT; i++)
    if (strcmp(argv[1], polnames[i]) == 0)
      which = i;
  if (which < 0) {
    printf("politiche: fifo sjf stcf rr mlfq lottery\n");
    return;
  }
  for (int i = 2; i < argc; i++) {
    char *eq = strchr(argv[i], '=');
    if (!eq) {
      printf("sched: parametro '%s' non valido\n", argv[i]);
      return;
    }
    *eq = 0;
    long v = atoi(eq + 1);
    int key = 0;
    if (strcmp(argv[i], "q") == 0) key = SC_QUANTUM;
    else if (strcmp(argv[i], "allot") == 0) key = SC_ALLOT;
    else if (strcmp(argv[i], "boost") == 0) key = SC_BOOST;
    else if (strcmp(argv[i], "levels") == 0) key = SC_LEVELS;
    else if (strcmp(argv[i], "seed") == 0) key = SC_SEED;
    else if (strcmp(argv[i], "stay") == 0) key = SC_STAY;
    if (!key || sysctl(key, v, 0) < 0) {
      printf("sched: parametro '%s=%d' non valido\n", argv[i], (int)v);
      return;
    }
  }
  sysctl(SC_POLICY, which, 0);
  sysctl(SC_SHOW, 0, 0);
}

static int builtin(int argc, char **argv)
{
  if (strcmp(argv[0], "help") == 0) {
    help();
  } else if (strcmp(argv[0], "sched") == 0) {
    cmd_sched(argc, argv);
  } else if (strcmp(argv[0], "trace") == 0) {
    if (argc == 2 && strcmp(argv[1], "on") == 0)
      sysctl(SC_TRACE, 1, 0);
    else if (argc == 2 && strcmp(argv[1], "off") == 0)
      sysctl(SC_TRACE, 0, 0);
    else
      printf("uso: trace on|off\n");
  } else if (strcmp(argv[0], "ps") == 0) {
    ps();
  } else if (strcmp(argv[0], "echo") == 0) {
    for (int i = 1; i < argc; i++)
      printf(i < argc - 1 ? "%s " : "%s", argv[i]);
    printf("\n");
  } else if (strcmp(argv[0], "halt") == 0) {
    halt();
  } else {
    return 0;
  }
  return 1;
}

static void runline(char *line)
{
  char *cmds[MAXCMD];
  int ncmd = 0;
  cmds[ncmd++] = line;
  for (char *s = line; *s; s++) {
    if (*s == '&') {
      *s = 0;
      if (ncmd == MAXCMD) {
        printf("sh: al massimo %d comandi insieme\n", MAXCMD);
        return;
      }
      cmds[ncmd++] = s + 1;
    }
  }

  char *argvs[MAXCMD][MAXTOK];
  int argcs[MAXCMD], tickets[MAXCMD];
  for (int i = 0; i < ncmd; i++) {
    char **av = argvs[i];
    int ac = tokenize(cmds[i], av, MAXTOK);
    tickets[i] = 0;
    if (ac > 0 && strncmp(av[0], "t=", 2) == 0) {   // prefisso t=N
      tickets[i] = atoi(av[0] + 2);
      for (int k = 0; k < ac; k++)
        av[k] = av[k + 1];
      ac--;
    }
    if (ac == 0) {
      if (ncmd > 1)
        printf("sh: comando vuoto\n");
      return;
    }
    argcs[i] = ac;
  }

  if (ncmd == 1 && builtin(argcs[0], argvs[0]))
    return;

  // Chiudi il cancello: i figli restano fermi finché non sono stati creati tutti.
  int pids[MAXCMD], n = 0;
  sysctl(SC_GATE, 1, 0);
  for (int i = 0; i < ncmd; i++) {
    int pid = fork();
    if (pid == 0) {
      exec(argvs[i][0], argvs[i]);
      printf("sh: %s: programma non trovato\n", argvs[i][0]);
      exit(1);
    }
    if (pid < 0) {
      printf("sh: fork fallita\n");
      continue;
    }
    pids[n++] = pid;
    long len = oracle_len(argcs[i], argvs[i]);
    if (len > 0)
      sysctl(SC_HINT, pid, len);
    if (tickets[i] > 0)
      sysctl(SC_TICKETS, pid, tickets[i]);
  }
  sysctl(SC_GATE, 0, 0);   // tutti arrivano adesso

  for (int left = n; left > 0;) {
    int w = wait(0);
    if (w < 0)
      break;
    for (int i = 0; i < n; i++)
      if (pids[i] == w)
        left--;
  }
}

int main(void)
{
  static char buf[128];
  printf("\nGlassOS shell: 'help' per l'elenco dei comandi\n");
  for (;;) {
    printf("glass$ ");
    int n = read(0, buf, sizeof(buf) - 1);
    if (n <= 0)
      continue;
    buf[n] = 0;
    if (buf[n - 1] == '\n')
      buf[n - 1] = 0;
    if (buf[0] == '#')   // commento (utile negli script delle demo)
      continue;
    runline(buf);
  }
}
