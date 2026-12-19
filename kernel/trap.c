// Gestione delle trap: chiamate di sistema, timer, eccezioni (OSTEP cap. 6).
#include "defs.h"
#include "riscv.h"
#include "proc.h"
#include "sched.h"

uint64 ticks;

extern char kernelvec[], uservec[];
void userret(struct trapframe *tf) __attribute__((noreturn));

void trapinit(void)
{
  w_stvec((uint64)kernelvec);
}

void timerinit(void)
{
  sbi_set_timer(r_time() + TIMEBASE / TICK_HZ);
  w_sie(r_sie() | SIE_STIE);
}

static const char *excname(uint64 scause)
{
  switch (scause) {
  case 0: return "instruction address misaligned";
  case 1: return "instruction access fault";
  case 2: return "illegal instruction";
  case 3: return "breakpoint";
  case 4: return "load address misaligned";
  case 5: return "load access fault";
  case 6: return "store address misaligned";
  case 7: return "store access fault";
  case 12: return "instruction page fault";
  case 13: return "load page fault";
  case 15: return "store page fault";
  default: return "eccezione";
  }
}

// Interrupt del timer: il kernel riprende il controllo della CPU.
static void clockintr(void)
{
  sbi_set_timer(r_time() + TIMEBASE / TICK_HZ);
  ticks++;
  console_poll();
  wake_timers();
  if (policy->global_tick)
    policy->global_tick();
}

// Trap arrivata dal programma utente.
void usertrap(void)
{
  w_stvec((uint64)kernelvec);
  struct proc *p = myproc();
  p->tf.epc = r_sepc();
  uint64 scause = r_scause();

  if (scause == SCAUSE_ECALL_U) {
    p->tf.epc += 4;   // al ritorno, salta l'istruzione ecall
    syscall();
  } else if (scause == SCAUSE_TIMER) {
    clockintr();
    p->runtime++;
    int preempt = policy->tick(p);   // la politica decide se togliere la CPU
    // Il processo ha appena finito il burst di CPU che aveva dichiarato:
    // nei prossimi microsecondi farà exit o I/O. Non lo interrompiamo,
    // così la fine del job coincide con il tick, come nei simulatori di OSTEP.
    if (p->burst_end && p->runtime >= p->burst_end) {
      p->burst_end = 0;
      preempt = 0;
    }
    if (preempt)
      yield(ENQ_PREEMPT);
  } else {
    kprintf("[kernel] pid %d (%s): %s, sepc=%p stval=%p: processo terminato\n",
            p->pid, p->name, excname(scause), r_sepc(), r_stval());
    kexit(-1);
  }
  usertrapret();
}

// Ritorno al programma utente.
void usertrapret(void)
{
  struct proc *p = myproc();
  intr_off();
  w_stvec((uint64)uservec);
  w_sscratch((uint64)&p->tf);
  uint64 x = r_sstatus();
  x &= ~SSTATUS_SPP;   // sret torna in modalità utente
  x |= SSTATUS_SPIE;   // con gli interrupt abilitati
  w_sstatus(x);
  w_sepc(p->tf.epc);
  userret(&p->tf);
}

// Trap arrivata mentre eravamo nel kernel (solo nel ciclo idle dello scheduler).
void kerneltrap(void)
{
  uint64 sepc = r_sepc();
  uint64 sstatus = r_sstatus();
  uint64 scause = r_scause();
  if (scause == SCAUSE_TIMER) {
    clockintr();
  } else {
    kprintf("kerneltrap: %s scause=%p sepc=%p stval=%p\n", excname(scause),
            scause, sepc, r_stval());
    panic("trap inattesa nel kernel");
  }
  w_sepc(sepc);
  w_sstatus(sstatus);
}
