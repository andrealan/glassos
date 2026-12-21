// The GlassOS shell.
//
//   job 30 & job 20 & job 10      start three jobs that arrive in the same tick
//   t=300 job 30 & job 30         t=N gives N tickets (lottery)
//   sched mlfq q=2 allot=2 boost=50
//   trace on | trace off | ps | help | halt
//   vm lazy=1 | vmmap PID | vtop PID ADDR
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

// The SJF/STCF "oracle": job lengths are written in their arguments.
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
  printf("built-in commands:\n"
         "  sched [fifo|sjf|stcf|rr|mlfq|lottery] [q=N] [allot=N] [boost=N] [levels=N] [stay=0|1] [seed=N]\n"
         "  trace on|off     '@ ...' lines with kernel events (for tools/gantt.py)\n"
         "  ps               process table\n"
         "  vm [lazy=0|1]    memory settings: lazy=1 allocates heap pages at the first access\n"
         "  vm frames=N replace=fifo|lru|opt|clock|random disk=T seed=N\n"
         "                   swap: N frames for heap pages (0 = off), policy, ticks per disk access\n"
         "  vm tlb=N tlbreplace=lru|fifo|random asid=0|1\n"
         "                   TLB model: N entries for heap pages (0 = off), policy, ASIDs\n"
         "  vm seg=off|bb|on [asize=KB]\n"
         "                   next programs: paging, base and bounds (address space of asize KB), segments\n"
         "  vm fit=first|best|worst|next   placement policy of the segment memory\n"
         "  segs [PID]       segment table of a process; without PID, the segment memory\n"
         "  xlate PID ADDR   translate with base and bounds or the segment table\n"
         "  compact          move the segments together (compaction)\n"
         "  vmstat [PID]     swap and TLB statistics: references, hits, misses, page-ins, page-outs\n"
         "  vmmap [PID]      regions and pages of a process (default: the shell)\n"
         "  vtop PID ADDR    translate a virtual address, level by level (ADDR in hex: 0x...)\n"
         "  echo TEXT        print TEXT\n"
         "  halt             power the machine off\n"
         "programs:\n"
         "  job N            use N ticks of CPU (1 tick = 10 ms)\n"
         "  iojob C I R      R times: C ticks of CPU, then I ticks of I/O\n"
         "  cpu STR [N]      OSTEP ch. 2: print STR every second, N times\n"
         "  forkdemo         OSTEP ch. 5: fork and wait\n"
         "  mem [N]          OSTEP ch. 2 and 13: an integer on the heap, incremented N times\n"
         "  heap KB [TOUCH]  grow the heap by KB kilobytes, touch TOUCH of them, show the map\n"
         "  fault KIND       invalid access on purpose: null, code, kernel, heap\n"
         "  stack            recursion until the stack overflows\n"
         "  refs 0,1,2,0,... touch heap pages in this order (as paging-policy.py -a)\n"
         "  refs loop N R    touch pages 0..N-1, R times (the looping workload)\n"
         "  wset N R         a job with a working set of N pages: R rounds, 1 tick per page\n"
         "  tlb N [R]        touch one int in each of N pages, R rounds: TLB hit rate\n"
         "  tlb sweep MAX [R]  the same for 1, 2, 4, ... MAX pages (the ch. 19 homework)\n"
         "  tlb array N SIZE OFF  an array of N elements of SIZE bytes, from OFF bytes into a page\n"
         "  seginfo          its own segments, and a few addresses translated\n"
         "  hold KB T [W [compact]]  wait W ticks, grow the heap by KB, hold it for T ticks\n"
         "  falloc [-p BEST|WORST|FIRST] [-l ORDER] [-C] -A +10,-0,...  a free-list allocator, as malloc.py\n"
         "  A & B & C        start A, B and C together (they arrive in the same tick)\n"
         "  t=N prog ...     give prog N lottery tickets\n");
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
    printf("policies: fifo sjf stcf rr mlfq lottery\n");
    return;
  }
  for (int i = 2; i < argc; i++) {
    char *eq = strchr(argv[i], '=');
    if (!eq) {
      printf("sched: invalid parameter '%s'\n", argv[i]);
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
      printf("sched: invalid parameter '%s=%d'\n", argv[i], (int)v);
      return;
    }
  }
  sysctl(SC_POLICY, which, 0);
  sysctl(SC_SHOW, 0, 0);
}

static const char *replnames[RP_COUNT] = { "fifo", "lru", "opt", "clock", "random" };
static const char *tlbnames[TP_COUNT] = { "lru", "fifo", "random" };
static const char *segnames[3] = { "off", "bb", "on" };
static const char *fitnames[FIT_COUNT] = { "first", "best", "worst", "next" };

static void cmd_vm(int argc, char **argv)
{
  int segmode = -1, asize = 0;
  for (int i = 1; i < argc; i++) {
    char *eq = strchr(argv[i], '=');
    long r = -1;
    if (eq) {
      *eq = 0;
      char *v = eq + 1;
      if (strcmp(argv[i], "lazy") == 0) {
        r = sysctl(SC_LAZY, atoi(v), 0);
      } else if (strcmp(argv[i], "frames") == 0) {
        r = sysctl(SC_FRAMES, atoi(v), 0);
      } else if (strcmp(argv[i], "disk") == 0) {
        r = sysctl(SC_DISK, atoi(v), 0);
      } else if (strcmp(argv[i], "seed") == 0) {
        r = sysctl(SC_VMSEED, atoi(v), 0);
      } else if (strcmp(argv[i], "seg") == 0) {
        for (int k = 0; k < 3; k++)
          if (strcmp(v, segnames[k]) == 0)
            r = segmode = k;
      } else if (strcmp(argv[i], "fit") == 0) {
        for (int k = 0; k < FIT_COUNT; k++)
          if (strcmp(v, fitnames[k]) == 0)
            r = sysctl(SC_SEGFIT, k, 0);
      } else if (strcmp(argv[i], "asize") == 0) {
        r = asize = atoi(v);
      } else if (strcmp(argv[i], "tlb") == 0) {
        r = sysctl(SC_TLB, atoi(v), 0);
      } else if (strcmp(argv[i], "asid") == 0) {
        r = sysctl(SC_ASID, atoi(v), 0);
      } else if (strcmp(argv[i], "tlbreplace") == 0) {
        for (int k = 0; k < TP_COUNT; k++)
          if (strcmp(v, tlbnames[k]) == 0)
            r = sysctl(SC_TLBREPL, k, 0);
      } else if (strcmp(argv[i], "replace") == 0) {
        for (int k = 0; k < RP_COUNT; k++)
          if (strcmp(v, replnames[k]) == 0)
            r = sysctl(SC_REPLACE, k, 0);
      }
      *eq = '=';
    }
    if (r < 0)
      printf("vm: invalid parameter '%s' (lazy=0|1 frames=N replace=fifo|lru|opt|clock|random disk=T seed=N\n"
             "    tlb=N tlbreplace=lru|fifo|random asid=0|1 seg=off|bb|on asize=KB fit=first|best|worst|next)\n", argv[i]);
  }
  if (segmode >= 0 || asize) {
    long r = sysctl(SC_SEGMODE, segmode >= 0 ? segmode : SEG_BB, asize);
    if (r == -2)
      printf("vm: segments need swap and the TLB off (frames=0 tlb=0)\n");
    else if (r < 0)
      printf("vm: asize must be a multiple of 4 KB between 32 and 1024\n");
  }
  sysctl(SC_VMSHOW, 0, 0);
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
      printf("usage: trace on|off\n");
  } else if (strcmp(argv[0], "ps") == 0) {
    ps();
  } else if (strcmp(argv[0], "vm") == 0) {
    cmd_vm(argc, argv);
  } else if (strcmp(argv[0], "vmstat") == 0) {
    if (sysctl(SC_VMSTAT, argc > 1 ? atoi(argv[1]) : 0, 0) < 0)
      printf("vmstat: no such process\n");
  } else if (strcmp(argv[0], "segs") == 0) {
    if (sysctl(SC_SEGSHOW, argc > 1 ? atoi(argv[1]) : 0, 0) < 0)
      printf("segs: no such process, or it does not use segments\n");
  } else if (strcmp(argv[0], "xlate") == 0) {
    if (argc != 3 || sysctl(SC_XLATE, atoi(argv[1]), atol(argv[2])) < 0)
      printf("usage: xlate PID ADDR (a process with base and bounds or segments)\n");
  } else if (strcmp(argv[0], "compact") == 0) {
    printf("compact: %ld pages moved\n", sysctl(SC_COMPACT, 0, 0));
  } else if (strcmp(argv[0], "vmmap") == 0) {
    if (vmmap(argc > 1 ? atoi(argv[1]) : 0) < 0)
      printf("vmmap: no such process\n");
  } else if (strcmp(argv[0], "vtop") == 0) {
    if (argc != 3)
      printf("usage: vtop PID ADDR\n");
    else if (vtop(atoi(argv[1]), atol(argv[2])) < 0)
      printf("vtop: no such process, or address beyond 39 bits\n");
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
        printf("sh: at most %d commands at once\n", MAXCMD);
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
    if (ac > 0 && strncmp(av[0], "t=", 2) == 0) {   // t=N prefix
      tickets[i] = atoi(av[0] + 2);
      for (int k = 0; k < ac; k++)
        av[k] = av[k + 1];
      ac--;
    }
    if (ac == 0) {
      if (ncmd > 1)
        printf("sh: empty command\n");
      return;
    }
    argcs[i] = ac;
  }

  if (ncmd == 1 && builtin(argcs[0], argvs[0]))
    return;

  // Close the gate: the children stay put until all of them have been created.
  int pids[MAXCMD], n = 0;
  sysctl(SC_GATE, 1, 0);
  for (int i = 0; i < ncmd; i++) {
    int pid = fork();
    if (pid == 0) {
      exec(argvs[i][0], argvs[i]);
      printf("sh: %s: program not found\n", argvs[i][0]);
      exit(1);
    }
    if (pid < 0) {
      printf("sh: fork failed\n");
      continue;
    }
    pids[n++] = pid;
    long len = oracle_len(argcs[i], argvs[i]);
    if (len > 0)
      sysctl(SC_HINT, pid, len);
    if (tickets[i] > 0)
      sysctl(SC_TICKETS, pid, tickets[i]);
  }
  sysctl(SC_GATE, 0, 0);   // everyone arrives now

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
  printf("\nGlassOS shell: type 'help' for the list of commands\n");
  for (;;) {
    printf("glass$ ");
    int n = read(0, buf, sizeof(buf) - 1);
    if (n <= 0)
      continue;
    buf[n] = 0;
    if (buf[n - 1] == '\n')
      buf[n - 1] = 0;
    if (buf[0] == '#')   // comment (useful in demo scripts)
      continue;
    runline(buf);
  }
}
