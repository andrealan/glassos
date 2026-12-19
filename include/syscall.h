// Numeri delle chiamate di sistema: condivisi da kernel e programmi utente.
#ifndef GLASSOS_SYSCALL_H
#define GLASSOS_SYSCALL_H

#define SYS_exit        1
#define SYS_fork        2
#define SYS_wait        3
#define SYS_exec        4
#define SYS_getpid      5
#define SYS_write       6
#define SYS_read        7
#define SYS_sleep       8
#define SYS_uptime      9
#define SYS_yield      10
#define SYS_getruntime 11
#define SYS_sysctl     12
#define SYS_ps         13
#define SYS_halt       14

// Chiavi di sysctl(chiave, a, b): le "manopole" del kernel.
#define SC_POLICY   1   // a = politica (SP_*)
#define SC_QUANTUM  2   // a = quanto di tempo in tick
#define SC_ALLOT    3   // a = allotment MLFQ, in quanti
#define SC_BOOST    4   // a = periodo del boost MLFQ in tick (0 = mai)
#define SC_SEED     5   // a = seme del generatore casuale (lottery)
#define SC_LEVELS   6   // a = numero di code MLFQ
#define SC_TRACE    7   // a = 1 accende la traccia, 0 la spegne
#define SC_GATE     8   // a = 1 trattiene i nuovi processi, 0 li fa arrivare tutti insieme
#define SC_HINT     9   // a = pid, b = durata del job (l'"oracolo" di SJF/STCF)
#define SC_TICKETS 10   // a = pid, b = biglietti della lotteria
#define SC_SHOW    11   // stampa la configurazione dello scheduler
#define SC_STAY    13   // a = 1: MLFQ azzera l'allotment dopo l'I/O (la vecchia regola, aggirabile)
#define SC_BURST   12   // a = tick di CPU che il chiamante sta per usare; restituisce il runtime finale

// Politiche di scheduling (OSTEP cap. 7, 8, 9)
#define SP_FIFO     0
#define SP_SJF      1
#define SP_STCF     2
#define SP_RR       3
#define SP_MLFQ     4
#define SP_LOTTERY  5
#define SP_COUNT    6

#endif
