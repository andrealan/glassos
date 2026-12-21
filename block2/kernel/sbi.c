// Calls into OpenSBI, the M-mode firmware that acts as our "BIOS".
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

// SBI base extension (EID 0x10): returns the value in a1, or -1 on error.
static long sbi_base(long fid)
{
  register long r_a0 asm("a0") = 0;
  register long r_a1 asm("a1") = 0;
  register long r_a6 asm("a6") = fid;
  register long r_a7 asm("a7") = 0x10;
  asm volatile("ecall" : "+r"(r_a0), "+r"(r_a1) : "r"(r_a6), "r"(r_a7) : "memory");
  return r_a0 == 0 ? r_a1 : -1;
}

// Print what the firmware tells us about itself.
void sbiinit(uint64 hartid, uint64 dtb)
{
  long spec = sbi_base(0), impl = sbi_base(1), ver = sbi_base(2);
  const char *name = impl == 1 ? "OpenSBI" : "unknown firmware";
  bootlog("sbi", "ch. 6", "%s v%ld.%ld in M-mode, SBI spec %ld.%ld, hart %lu, device tree 0x%lx",
          name, ver >> 16, ver & 0xffff, (spec >> 24) & 0x7f, spec & 0xffffff, hartid, dtb);
}

// Program the next timer interrupt (TIME extension).
void sbi_set_timer(uint64 t)
{
  sbi_call(0x54494D45, 0, t, 0);
}

// Power the machine off (SRST extension); QEMU exits.
void sbi_shutdown(void)
{
  sbi_call(0x53525354, 0, 0, 0);
  sbi_call(8, 0, 0, 0);   // legacy interface, for older firmware
  panic("shutdown failed");
}
