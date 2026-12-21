// Access to the RISC-V control and status registers (CSRs) in supervisor mode.
#ifndef GLASSOS_RISCV_H
#define GLASSOS_RISCV_H
#include "types.h"

#define SSTATUS_SPP   (1UL << 8)   // previous mode: 1 = supervisor, 0 = user
#define SSTATUS_SPIE  (1UL << 5)   // interrupts enabled before the trap
#define SSTATUS_SIE   (1UL << 1)   // interrupts enabled in supervisor mode
#define SIE_STIE      (1UL << 5)   // enable the timer interrupt

#define SCAUSE_INTR   (1UL << 63)
#define SCAUSE_TIMER  (SCAUSE_INTR | 5)
#define SCAUSE_ECALL_U 8

#define CSR_READ(name) ({ uint64 _x; asm volatile("csrr %0, " #name : "=r"(_x)); _x; })
#define CSR_WRITE(name, v) asm volatile("csrw " #name ", %0" : : "r"((uint64)(v)))

static inline uint64 r_sstatus(void) { return CSR_READ(sstatus); }
static inline void w_sstatus(uint64 x) { CSR_WRITE(sstatus, x); }
static inline uint64 r_sie(void) { return CSR_READ(sie); }
static inline void w_sie(uint64 x) { CSR_WRITE(sie, x); }
static inline uint64 r_scause(void) { return CSR_READ(scause); }
static inline uint64 r_sepc(void) { return CSR_READ(sepc); }
static inline void w_sepc(uint64 x) { CSR_WRITE(sepc, x); }
static inline uint64 r_stval(void) { return CSR_READ(stval); }
static inline void w_stvec(uint64 x) { CSR_WRITE(stvec, x); }
static inline void w_sscratch(uint64 x) { CSR_WRITE(sscratch, x); }
static inline void w_satp(uint64 x) { CSR_WRITE(satp, x); }
static inline uint64 r_satp(void) { return CSR_READ(satp); }
static inline uint64 r_time(void) { return CSR_READ(time); }

static inline void sfence_vma(void) { asm volatile("sfence.vma zero, zero"); }
static inline void wfi(void) { asm volatile("wfi"); }
static inline void intr_on(void) { w_sstatus(r_sstatus() | SSTATUS_SIE); }
static inline void intr_off(void) { w_sstatus(r_sstatus() & ~SSTATUS_SIE); }

// Sv39 paging (OSTEP ch. 18-20): 3 levels of 512 entries, 4 KB pages.
#define PTE_V (1L << 0)
#define PTE_R (1L << 1)
#define PTE_W (1L << 2)
#define PTE_X (1L << 3)
#define PTE_U (1L << 4)
#define PTE_A (1L << 6)
#define PTE_D (1L << 7)

#define PGROUNDUP(a)   (((a) + PGSIZE - 1) & ~(PGSIZE - 1))
#define PGROUNDDOWN(a) ((a) & ~(PGSIZE - 1))
#define PA2PTE(pa)     ((((uint64)(pa)) >> 12) << 10)
#define PTE2PA(pte)    (((pte) >> 10) << 12)
#define PTE_FLAGS(pte) ((pte) & 0x3FF)
#define PX(level, va)  ((((uint64)(va)) >> (12 + 9 * (level))) & 0x1FF)
#define MAKE_SATP(pt)  ((8UL << 60) | (((uint64)(pt)) >> 12))

#endif
