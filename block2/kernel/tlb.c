// The TLB (OSTEP ch. 19), as a software model.
//
// The real TLB of the CPU (here, the one QEMU emulates) cannot be seen from
// software: no instruction says whether a translation hit or missed. So
// GlassOS models one. "vm tlb=N" gives the model N entries; each entry
// caches the translation of one heap page of one process.
//
// The model sees the references thanks to the trick of swap (kernel/swap.c):
// of each process's heap pages, only the "hot" one is valid in the page
// table, so every time the program moves to another page it faults, and
// swapfault() calls tlbref(). Accesses to the same page in a row are always
// hits (its entry has just been used), so counting the changes of page is
// enough.
//
// To stay exact, the model keeps one rule: a valid hot page is always in
// the TLB. When an entry leaves the TLB (replacement, flush on a context
// switch, page-out), its page stops being valid: the next access to it
// faults, and the model counts a miss.
//
// Only heap pages are modelled, like a data TLB: code and stack are not
// counted. The real kernel, in kernel/vm.c, flushes the real TLB with
// sfence.vma at every context switch (kvmuse), because GlassOS does not use
// the ASID field of satp.
#include "defs.h"
#include "riscv.h"
#include "proc.h"
#include "swap.h"
#include "../include/syscall.h"

#define NTLB 64   // at most 64 entries, like the L1 data TLB of many CPUs

struct tlbent {
  struct proc *p;     // owner (0 = empty entry)
  int asid;           // the owner's pid: the ASID of OSTEP 19.5
  uint64 va;          // virtual address of the page
  uint64 loaded;      // when it entered the TLB (FIFO)
  uint64 lastref;     // last use (LRU)
};

static struct tlbent tlb[NTLB];
int tlb_size;                 // entries in the model; 0 = off
static int tlb_asid;          // 1: entries tagged with the ASID, no flush on switch
static int tlb_policy;        // TP_LRU, TP_FIFO, TP_RANDOM
static const char *tpname[] = { "lru", "fifo", "random" };
static uint64 now;            // counts the lookups: the "time" of LRU and FIFO
static struct proc *last;     // the process that ran last
static struct {
  uint64 lookups, hits, misses, flushes, switches;
} st;

static int pageno(struct proc *p, uint64 va)
{
  return (va - p->rg[RG_HEAP].start) / PGSIZE;
}

// An entry leaves the TLB. If it was the hot page of its process, that page
// stops being valid in the page table (the rule above).
static void drop(struct tlbent *e)
{
  if (e->p && e->p->hot == e->va)
    swapcool(e->p);
  e->p = 0;
}

static void flush(void)
{
  for (int i = 0; i < tlb_size; i++)
    drop(&tlb[i]);
}

static struct tlbent *victim(void)
{
  struct tlbent *v = 0;
  for (int i = 0; i < tlb_size; i++) {
    if (!tlb[i].p)
      return &tlb[i];   // a free entry
    if (tlb_policy == TP_LRU && (!v || tlb[i].lastref < v->lastref))
      v = &tlb[i];
    if (tlb_policy == TP_FIFO && (!v || tlb[i].loaded < v->loaded))
      v = &tlb[i];
  }
  if (tlb_policy == TP_RANDOM)
    v = &tlb[repl_rand() % tlb_size];
  return v;
}

static struct tlbent *lookup(struct proc *p, uint64 va)
{
  for (int i = 0; i < tlb_size; i++)
    if (tlb[i].p == p && tlb[i].asid == p->pid && tlb[i].va == va)
      return &tlb[i];
  return 0;
}

// The process p accesses the heap page va (it has just faulted on it).
void tlbref(struct proc *p, uint64 va)
{
  if (!tlb_size)
    return;
  now++;
  st.lookups++;
  struct tlbent *e = lookup(p, va);
  if (e) {
    st.hits++;
    p->tlbhits++;
    e->lastref = now;
    trace("TLB pid=%d page=%d hit", p->pid, pageno(p, va));
    return;
  }
  // Miss: the hardware walks the page table (3 memory accesses in Sv39,
  // see vtop) and puts the translation in an entry.
  st.misses++;
  p->tlbmisses++;
  e = victim();
  if (e->p) {
    trace("TLB pid=%d page=%d miss victim=%d:%d", p->pid, pageno(p, va),
          e->p->pid, pageno(e->p, e->va));
    drop(e);
  } else {
    trace("TLB pid=%d page=%d miss victim=-", p->pid, pageno(p, va));
  }
  e->p = p;
  e->asid = p->pid;
  e->va = va;
  e->loaded = e->lastref = now;
}

// The scheduler is about to run p.
void tlbswitch(struct proc *p)
{
  if (!tlb_size || p == last)
    return;
  st.switches++;
  if (!tlb_asid) {   // without ASIDs the TLB cannot tell the processes apart
    flush();
    st.flushes++;
    trace("TLBFLUSH pid=%d", p->pid);
  }
  last = p;
}

// The page leaves memory, or the process its address space (a shootdown).
void tlbinval(struct proc *p, uint64 va)
{
  struct tlbent *e = lookup(p, va);
  if (e)
    e->p = 0;
}

void tlbforget(struct proc *p)
{
  for (int i = 0; i < NTLB; i++)
    if (tlb[i].p == p)
      tlb[i].p = 0;
  if (last == p)
    last = 0;
}

void tlbstats(struct proc *p)
{
  uint64 hits = p ? p->tlbhits : st.hits, misses = p ? p->tlbmisses : st.misses;
  uint64 n = hits + misses;
  if (p)
    kprintf("pid %d (%s): ", p->pid, p->name);
  kprintf("TLB %lu lookups, %lu hits, %lu misses", n, hits, misses);
  if (n) {
    uint64 r = (hits * 10000 + n / 2) / n;
    kprintf(", hit rate %lu.%02lu%%", r / 100, r % 100);
  }
  kprintf("\n");
  if (!p)
    kprintf("context switches %lu, TLB flushes %lu\n", st.switches, st.flushes);
}

static void reset(void)
{
  // Entries are dropped and every hot page cooled: from now on the model
  // sees every change of page.
  for (int i = 0; i < NTLB; i++)
    tlb[i].p = 0;
  for (struct proc *p = procs; p < &procs[NPROC]; p++)
    if (p->hot)
      swapcool(p);
  memset(&st, 0, sizeof(st));
  last = 0;
}

void tlbshow(void)
{
  if (tlb_size)
    kprintf("tlb: %d entries, replace=%s, asid=%d (%s)\n", tlb_size,
            tpname[tlb_policy], tlb_asid,
            tlb_asid ? "no flush on a context switch" : "flush on every context switch");
  else
    kprintf("tlb: off (vm tlb=N for a TLB of N entries, at most %d)\n", NTLB);
}

void tlbinit(void)
{
  bootlog("tlb", "ch. 19", "software TLB model, off: up to %d entries, lru fifo random, asid", NTLB);
}

long tlbctl(int key, long a, long b)
{
  (void)b;
  switch (key) {
  case SC_TLB:
    if (a < 0 || a > NTLB || (a && mem_seg))
      return -1;
    tlb_size = a;
    reset();
    trace("TLBPOLICY size=%d replace=%s asid=%d", tlb_size, tpname[tlb_policy], tlb_asid);
    return 0;
  case SC_TLBREPL:
    if (a < 0 || a >= TP_COUNT)
      return -1;
    tlb_policy = a;
    reset();
    return 0;
  case SC_ASID:
    tlb_asid = a != 0;
    reset();
    return 0;
  case SC_TLBSTAT:   // the caller's misses, for the "tlb" program
    return tlb_size ? (long)myproc()->tlbmisses : -1;
  }
  return -1;
}
