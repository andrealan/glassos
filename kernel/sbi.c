// Chiamate a OpenSBI, il firmware in modalità M che ci fa da "BIOS".
#include "defs.h"

static long sbi_call(long eid, long fid, long a0, long a1)
{
  register long r_a0 asm("a0") = a0;
  register long r_a1 asm("a1") = a1;
  register long r_a6 asm("a6") = fid;
  register long r_a7 asm("a7") = eid;
  asm volatile("ecall" : "+r"(r_a0), "+r"(r_a1) : "r"(r_a6), "r"(r_a7) : "memory");
  return r_a0;
}

// Programma il prossimo interrupt del timer (estensione TIME).
void sbi_set_timer(uint64 t)
{
  sbi_call(0x54494D45, 0, t, 0);
}

// Spegne la macchina (estensione SRST); QEMU termina.
void sbi_shutdown(void)
{
  sbi_call(0x53525354, 0, 0, 0);
  sbi_call(8, 0, 0, 0);   // vecchia interfaccia, per firmware datati
  panic("shutdown fallito");
}
