// Costanti del sistema. Cambiale qui e ricompila.
#ifndef GLASSOS_PARAM_H
#define GLASSOS_PARAM_H

#define NPROC         32           // processi al massimo
#define KSTACK_SIZE   8192         // stack del kernel per ogni processo
#define PGSIZE        4096
#define PHYSTOP       0x88000000UL // fine della RAM (QEMU -m 128M)
#define UART0         0x10000000UL // UART 16550 della macchina "virt"

// Spazio di indirizzamento utente: il secondo gigabyte (indice 1 della
// tabella radice Sv39). Il kernel occupa gli indici 0 (dispositivi) e 2 (RAM).
#define USER_BASE     0x40000000UL
#define USER_TOP      0x80000000UL
#define USTACK_PAGES  4

#define TIMEBASE      10000000UL   // frequenza del timer di QEMU virt (10 MHz)
#define TICK_HZ       100          // 1 tick = 10 ms
#define MAXARG        16
#define MAXLEVELS     8            // code MLFQ al massimo

#endif
