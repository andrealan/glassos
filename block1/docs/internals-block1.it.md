*[English](internals-block1.md) | Italiano*

# GlassOS, blocco 1: dispensa sugli internals

> Tutti i comandi si danno dalla cartella `block1` del repository.

Questa dispensa spiega come è fatto dentro il blocco 1 di GlassOS, il sistema
operativo didattico che accompagna OSTEP (*Operating Systems: Three Easy
Pieces*). Segue l'ordine del libro: processi, limited direct execution,
scheduling, memoria. Ogni numero e ogni indirizzo riportato viene dal codice
reale e da un avvio reale in QEMU.

Per installare GlassOS, usare la shell e lanciare le demo vedi il
[README](../README.it.md).

## Indice

0. [Come leggere questa dispensa](#0-come-leggere-questa-dispensa)
1. [Il quadro generale](#1-il-quadro-generale)
2. [L'avvio](#2-lavvio)
3. [I processi](#3-i-processi-cap-4-5) (cap. 4-5)
4. [Limited direct execution](#4-limited-direct-execution-cap-6) (cap. 6)
5. [Lo scheduling](#5-lo-scheduling-cap-7-9) (cap. 7-9)
6. [La memoria](#6-la-memoria-cap-13-17-20) (cap. 13, 17-20)
7. [Chiamate di sistema, interrupt e UART](#7-chiamate-di-sistema-interrupt-e-uart-cap-6-36) (cap. 6, 36)

Appendici: [A. Mappa dei file](#appendice-a-mappa-dei-file) ·
[B. Strutture dati del kernel](#appendice-b-strutture-dati-del-kernel) ·
[C. Glossario](#appendice-c-glossario)

---

## 0. Come leggere questa dispensa

**Dove trovare un capitolo di OSTEP:**

| Capitolo OSTEP | Sezione |
|---|---|
| 2 Introduzione | §1 |
| 4 Processi, 5 API dei processi | §3 |
| 6 Limited direct execution | §4, e §2 per l'avvio |
| 7 Scheduling, 8 MLFQ, 9 Lottery | §5 |
| 13 Spazi di indirizzamento, 17 Spazio libero, 18-20 Paginazione | §6 |
| 36 Dispositivi di I/O | §7.4 |

La tabella completa capitoli ↔ componenti, compresi quelli dei blocchi futuri,
è nel [README](../README.it.md#capitoli-di-ostep-e-componenti-di-glassos).

**Come sono fatte le sezioni 3-7.** Hanno tutte la stessa struttura:

- **In breve:** capitolo di OSTEP, file coinvolti, righe `[boot]` corrispondenti;
- **l'idea:** il concetto del libro in un paragrafo, e come lo realizza GlassOS;
- **come funziona:** il dettaglio, con il codice;
- **come osservarlo:** che cosa scrivere nella shell o nel debugger per vederlo;
- **domande di ripasso**, con le soluzioni nascoste in un riquadro apribile.

**Due modi di leggerla.**

- *Per una lezione* (circa 30 minuti): §1, §2.1, e in ogni sezione da 3 a 7
  solo "In breve", la prima sottosezione e i diagrammi.
- *Completa:* nell'ordine. Le sezioni si appoggiano alle precedenti: la §4 usa
  i processi della §3, la §5 usa il timer della §4.

Le appendici sono per la consultazione: la mappa dei file, il catalogo delle
strutture dati e un glossario dei termini.

---

## 1. Il quadro generale

### 1.1 I livelli di privilegio

GlassOS gira su una macchina RISC-V a 64 bit emulata da QEMU. Ci sono quattro
livelli, ognuno con il proprio privilegio:

```
┌──────────────────────────────────────────────┐
│ U-mode   programmi utente: init, sh, job ... │  user/
├──────────────────────────────────────────────┤
│ S-mode   kernel GlassOS                      │  kernel/
├──────────────────────────────────────────────┤
│ M-mode   OpenSBI (firmware)                  │  fornito da QEMU (-bios default)
├──────────────────────────────────────────────┤
│ QEMU     macchina "virt": CPU, 128 MB, UART  │
└──────────────────────────────────────────────┘
```

- **U-mode** (User): i programmi non possono toccare l'hardware né la memoria del kernel.
- **S-mode** (Supervisor): il kernel gestisce processi, memoria e trap.
- **M-mode** (Machine): OpenSBI, il firmware. Avvia la macchina e offre al kernel pochi
  servizi tramite l'istruzione `ecall`: programmare il timer e spegnere.

Il kernel è **monolitico** (tutto in un unico programma) e gira su **una sola
CPU**. Esegue con gli interrupt spenti, tranne nel ciclo idle dello scheduler:
per questo nel blocco 1 non servono lock.

### 1.2 Le cartelle

```
glassos/
├── kernel/     il kernel (circa 2050 righe di C e assembly)
├── user/       programmi utente e una piccola libreria C
├── include/    syscall.h: numeri delle chiamate di sistema, condiviso
├── lib/        format.c: il printf usato sia dal kernel sia dai programmi
├── tools/      gantt.py (traccia → Gantt) e run.sh (esegue le demo)
├── demos/      script delle demo
└── Makefile
```

### 1.3 Come si costruisce l'immagine

`make` produce un unico file, `build/kernel.elf`, che contiene **sia il kernel sia
i programmi utente**. Non c'è un file system (arriva nel blocco 5), quindi i
programmi vengono incorporati nel kernel:

```
 user/init.c ─┐
 user/sh.c   ─┤  gcc + user/user.ld        build/user/init, sh, job ...
 user/job.c  ─┼─────────────────────────►  (file ELF, indirizzo 0x40001000)
 ...         ─┘  + start.S, usys.S, ulib.c          │
                                                    │ Makefile genera
                                                    ▼
                                           build/userprogs.S
                                           (.incbin di ogni programma
                                            + la tabella progtab)
                                                    │
 kernel/*.c, kernel/*.S ─┐                          │
 lib/format.c           ─┼── gcc + kernel/kernel.ld ┴──►  build/kernel.elf
                         │   (indirizzo 0x80200000)       build/kernel.asm
```

- `kernel/kernel.ld` (linker script) mette il kernel a `0x80200000`, l'indirizzo dove
  OpenSBI salta. Definisce anche i simboli `__bss_start`, `__bss_end` ed `end`,
  quest'ultimo la fine del kernel, da cui parte la memoria libera.
- `user/user.ld` mette ogni programma a `0x40001000`, nello spazio utente, con tre
  segmenti separati: codice (R X), costanti (R), dati (R W).
- `exec()` cerca i programmi per nome nella tabella `progtab`.
- `build/kernel.asm` è il disassemblato del kernel con il sorgente C accanto: utile con gdb.

---

## 2. L'avvio

### 2.1 Le sei fasi

Dall'accensione al prompt passano sei fasi. Ognuna lavora in una modalità di
privilegio diversa e lascia pronto quello che serve alla successiva.

```
 QEMU ──► OpenSBI ──► _entry ──► main() ──► primo processo ──► shell
          (M-mode)    (S-mode,   (S-mode,   (da S a U)         (U-mode)
                      assembly)  C)
```

| Fase | Modalità | Chi | Che cosa fa | Che cosa lascia pronto |
|---|---|---|---|---|
| 1 | | QEMU | crea la macchina `virt` (una CPU, 128 MB di RAM da `0x80000000`, UART, timer); carica OpenSBI e `kernel.elf` a `0x80200000` | hardware e immagini in RAM |
| 2 | M | OpenSBI | configura la UART e stampa il suo banner, protegge la propria memoria, delega le trap a S-mode, salta al kernel | la CPU in S-mode, la UART funzionante |
| 3 | S | `_entry` (`entry.S`) | azzera la `.bss`, prepara uno stack, chiama `main` | si può eseguire codice C |
| 4 | S | `main()` (`main.c`) | inizializza i componenti uno dopo l'altro (§2.2) | memoria, paginazione, processi, scheduler, trap, timer |
| 5 | S → U | `scheduler`, `usertrapret` | sceglie il processo 1 e "ritorna" in modalità utente | il primo programma utente in esecuzione |
| 6 | U | `init`, `sh` | `init` crea la shell; la shell stampa il prompt e si addormenta in `read()` | il prompt `glass$` |

Dopo la fase 6 il kernel non fa più niente di sua iniziativa: rientra solo
quando un programma fa una chiamata di sistema, quando scatta il timer o quando
c'è un errore. A ogni tick controlla la UART, e quando premi Invio sveglia la shell.

### 2.2 Perché i componenti si inizializzano in quest'ordine

`main()` chiama le funzioni di inizializzazione in un ordine preciso: ogni
componente usa quelli inizializzati prima.

| # | Funzione | Componente | Perché a questo punto |
|---|---|---|---|
| 1 | `sbiinit`, `imageinfo` | firmware, immagine | stampano solo informazioni |
| 2 | `uartinit` | console | serve subito per stampare; è già configurata da OpenSBI |
| 3 | `kinit` | allocatore di pagine | è la base: senza pagine libere non si costruisce niente |
| 4 | `kvminit` | paginazione | la tabella del kernel è una pagina presa da `kalloc` |
| 5 | `procinit` | tabella dei processi | è statica e già azzerata: deve solo esistere prima del primo processo |
| 6 | `sched_init` | scheduler | un processo pronto deve trovare una politica che lo metta in coda |
| 7 | `trapinit` | trap | `stvec` va impostato **prima** del timer: il primo interrupt deve sapere dove andare |
| 8 | `timerinit` | timer | da qui in poi il kernel può riprendersi la CPU |
| 9 | `progsinit` | programmi | elenca ciò che `exec` può caricare |
| 10 | `userinit` | primo processo | ha bisogno di memoria, paginazione, tabella dei processi e scheduler |
| 11 | `scheduler` | ciclo dello scheduler | non ritorna: il boot del kernel è finito |

Il passo 4 è il più delicato: la paginazione si accende mentre il kernel sta
girando. Funziona perché la RAM è mappata con indirizzo virtuale uguale a
quello fisico (§6.5).

### 2.3 Passo per passo

```
 QEMU accende la CPU
   │  (pc = 0x1000, ROM di reset di QEMU)
   ▼
 ┌─ M-mode ── OpenSBI (0x80000000) ─────────────────────────────────────────┐
 │  inizializza la macchina e la UART, protegge la propria memoria,         │
 │  stampa "OpenSBI ... Domain0 ... Boot HART ...", delega le trap a S-mode │
 │  salta a 0x80200000 in S-mode con a0 = id CPU, a1 = device tree          │
 └──────────────────────────────────────────────────────────────────────────┘
   ▼
 ┌─ S-mode ── kernel/entry.S: _entry ───────────────────────────────────────┐
 │  1. azzera la .bss (variabili globali non inizializzate)                 │
 │  2. sp = stack0_top (uno stack da 16 KB per l'avvio)                     │
 │  3. call main                                                            │
 └──────────────────────────────────────────────────────────────────────────┘
   ▼
 ┌─ kernel/main.c: main(hartid, dtb) ───────────────────────────────────────┐
 │  kprintf    "GlassOS - a glass-box operating system for OSTEP"           │
 │  sbiinit()     sbi.c     versione di OpenSBI, hart, device tree          │
 │  imageinfo()   main.c    sezioni dell'immagine del kernel                │
 │  uartinit()    uart.c    la UART è già configurata da OpenSBI            │
 │  kinit()       kalloc.c  tutta la RAM libera in una free list di pagine  │
 │  kvminit()     vm.c      tabella delle pagine del kernel; attiva Sv39    │
 │  procinit()    proc.c    tabella dei processi: tutti UNUSED              │
 │  sched_init()  sched.c   politica iniziale: round robin, quanto 1        │
 │  trapinit()    trap.c    stvec = kernelvec (dove saltare per le trap)    │
 │  timerinit()   trap.c    primo interrupt del timer tra 10 ms; abilita    │
 │  progsinit()   exec.c    elenca i programmi incorporati nel kernel       │
 │  userinit()    proc.c    crea il processo 1 ed esegue kexec("init")      │
 │  scheduler()   proc.c    ciclo infinito: non ritorna mai                 │
 └──────────────────────────────────────────────────────────────────────────┘
   ▼
 ┌─ primo context switch ───────────────────────────────────────────────────┐
 │  scheduler() sceglie init → swtch() → forkret() → usertrapret()          │
 │  → userret: ricarica i registri, sret                                    │
 │  la CPU passa in U-mode all'indirizzo 0x40001000                         │
 └──────────────────────────────────────────────────────────────────────────┘
   ▼
 ┌─ U-mode ─────────────────────────────────────────────────────────────────┐
 │  init: _start (user/start.S) → main() → fork() → il figlio fa exec("sh") │
 │  sh:   "GlassOS shell: type 'help' ..."  →  prompt  glass$               │
 └──────────────────────────────────────────────────────────────────────────┘
```

Come il primo processo arriva in modalità utente è spiegato nel §3.5.

### 2.4 Che cosa si vede all'avvio

Ogni funzione di inizializzazione stampa una riga `[boot]` con il nome del
componente, il capitolo di OSTEP che implementa e i dati reali di questa
macchina. Ecco l'output dopo le righe di OpenSBI (la versione di OpenSBI e gli
indirizzi dipendono da QEMU e dalla build):

```
GlassOS - a glass-box operating system for OSTEP
[boot] sbi      ch. 6     OpenSBI v1.3 in M-mode, SBI spec 1.0, hart 0, device tree 0x87e00000
[boot] kernel   -         image 0x80200000-0x8027f000, 508 KB: text 14, rodata 194, data 1, bss 292 KB
[boot] kernel   ch. 6     S-mode, .bss cleared, boot stack stack0 (16 KB)
[boot] uart     ch. 36    16550 at 0x10000000, polled, set up by OpenSBI
[boot] kalloc   ch. 17    free list 0x8027f000-0x88000000: 32129 pages of 4 KB (125 MB)
[boot] vm       ch. 18-20 kernel page table 0x87fff000: devices 0-1 GB, RAM 2-3 GB (identity)
[boot] vm       ch. 18-20 Sv39 on, satp 0x8000000000087fff; user space 0x40000000-0x80000000
[boot] proc     ch. 4     32 slots at 0x80276160, kernel stacks 32 x 8 KB at 0x80236160
[boot] sched    ch. 7-9   policy rr q=1; plugins: fifo sjf stcf rr mlfq lottery
[boot] trap     ch. 6     stvec = kernelvec 0x80203260; uservec 0x802032c0, userret 0x80203342
[boot] trap     ch. 6     14 system calls: number in a7, arguments in a0-a5
[boot] timer    ch. 6     100 Hz, 1 tick = 10 ms = 100000 cycles at 10 MHz, via SBI
[boot] exec     ch. 5     7 programs in .rodata: init sh job iojob cpu forkdemo systest
[boot] proc     ch. 4-5   pid 1 init: page table 0x87ffd000, 10 pages, entry 0x40001000, sp 0x7fffffe0
[boot] sched    ch. 6-7   scheduler loop: interrupts on only when idle
```

| Riga | Funzione | Che cosa dice |
|---|---|---|
| `sbi` | `sbiinit` (`sbi.c`) | chiede a OpenSBI, con la sua estensione "base", versione e implementazione. `hart` e `device tree` sono i valori di `a0` e `a1` passati da OpenSBI a `_entry`, che arrivano intatti a `main` |
| `kernel` | `imageinfo` (`main.c`) | dimensione delle sezioni, dai simboli definiti in `kernel.ld`. `rodata` è grande perché contiene i programmi utente |
| `uart` | `uartinit` (`uart.c`) | la seriale non va programmata: lo ha già fatto il firmware |
| `kalloc` | `kinit` (`kalloc.c`) | l'intervallo della free list e il numero di pagine (§6.4) |
| `vm` | `kvminit` (`vm.c`) | dove sta la tabella del kernel (la prima pagina data da `kalloc`, la più alta della RAM) e il valore di `satp` (§6.5): `8` in cima è la modalità Sv39, il resto è il numero di pagina della tabella |
| `proc` | `procinit` (`proc.c`) | la tabella dei processi e gli stack del kernel, entrambi nella `.bss` |
| `sched` | `sched_init` (`sched.c`) | la politica iniziale e i plugin disponibili |
| `trap` | `trapinit` (`trap.c`) | gli indirizzi dei tre punti d'ingresso e uscita delle trap (§4) |
| `timer` | `timerinit` (`trap.c`) | la frequenza del tick (§4.6) |
| `exec` | `progsinit` (`exec.c`) | i programmi che `exec` può caricare |
| `proc` | `userinit` (`proc.c`) | il primo processo e le 10 pagine che usa (§6.6) |
| `sched` | `main` | da qui in poi il kernel vive nel ciclo dello scheduler |

La corrispondenza completa tra capitoli e componenti è nella tabella del
[README](../README.it.md#capitoli-di-ostep-e-componenti-di-glassos).

La memoria dopo l'avvio, e come si arriva lì, è descritta in dettaglio nel §6.

### Domande di ripasso

1. Perché il kernel viene collegato all'indirizzo `0x80200000` e non a `0x80000000`?
2. Che cosa succederebbe se `_entry` non azzerasse la `.bss`?
3. Perché `trapinit()` deve venire prima di `timerinit()`?

<details>
<summary><b>Soluzioni</b></summary>

1. Perché da `0x80000000` a circa `0x80060000` c'è OpenSBI, che protegge la
   propria memoria. Per convenzione OpenSBI salta a `0x80200000` (lo si vede
   nella riga "Domain0 Next Address" all'avvio).
2. Le variabili globali partirebbero con valori casuali: per esempio la free
   list di `kalloc` o gli stati dei processi in `procs[]`. Il C garantisce che
   le globali partano da zero, e qui non c'è un sistema operativo sotto che lo faccia.
3. Perché il primo interrupt del timer arriva 10 ms dopo `timerinit()`, e la
   CPU salta all'indirizzo scritto in `stvec`. Se `stvec` non fosse ancora
   impostato, salterebbe a un indirizzo qualunque.

</details>

---

## 3. I processi (cap. 4-5)

> **In breve.** OSTEP cap. 4 (il processo) e 5 (l'API dei processi).
> File: `kernel/proc.h`, `kernel/proc.c`, `kernel/exec.c`, `user/sh.c`, `user/init.c`.
> Righe `[boot]`: `proc` (la tabella), `exec` (i programmi), `proc` (il primo processo).

### 3.1 L'idea

Un processo è un **programma in esecuzione**: il codice più tutto lo stato che
serve per fermarlo e riprenderlo (registri, memoria). Il kernel
tiene questo stato in una struttura per processo e in una tabella. Con quattro
chiamate, `fork`, `exec`, `exit` e `wait`, si costruisce una shell come quella
Unix descritta nel capitolo 5.

### 3.2 `struct proc` e la tabella dei processi

```c
struct proc {
  enum procstate state;     // UNUSED, USED, HELD, RUNNABLE, RUNNING, SLEEPING, ZOMBIE
  int pid;  char name[16];  struct proc *parent;
  void *chan;               // su cosa dorme
  pagetable_t pagetable;    // la sua memoria
  struct trapframe tf;      // registri utente, salvati a ogni trap
  struct context ctx;       // registri del kernel, salvati da swtch
  uint64 t_arrive, t_first, t_end, runtime;   // statistiche per le metriche
  int level, tickets; long hint; ...          // campi delle politiche
};
```

Le 32 `struct proc` stanno in un array statico nella `.bss` del kernel, accanto
ai 32 stack del kernel da 8 KB:

```c
struct proc procs[NPROC];                                      // proc.c, NPROC = 32
static char kstacks[NPROC][KSTACK_SIZE] __attribute__((aligned(16)));
```

| Simbolo | Indirizzo (build attuale) | Dimensione |
|---|---|---|
| `kstacks` | `0x80236160` | 256 KB |
| `procs` | `0x80276160` | 32 × 528 byte = 16,5 KB |

Dentro ogni `struct proc` ci sono anche `trapframe` e `context`. Il campo
`pagetable` invece è solo un puntatore: le tabelle delle pagine e la memoria del
programma vengono da `kalloc` (§6).

Perché statico:
- non serve un allocatore per oggetti piccoli: `kalloc` consegna solo pagine
  da 4 KB, e una `struct proc` ne occupa 528 byte;
- `_entry` azzera la `.bss` e `UNUSED` vale 0, quindi all'avvio tutti gli slot
  sono già liberi;
- `fork` non alloca niente: `allocproc()` prende il primo slot `UNUSED` e gli
  assegna lo stack `kstacks[i]`.

Il prezzo è un limite fisso: con 32 processi vivi (zombie compresi) `fork`
restituisce -1. Linux invece alloca ogni `task_struct` dinamicamente.

### 3.3 Gli stati di un processo

```
           fork()                  scelto dallo scheduler
 [HELD] ──────────► [RUNNABLE] ─────────────────────► [RUNNING]
                     ▲     ▲  ◄──── tick: la politica ──┘ │  │
                     │     │        toglie la CPU         │  │
                     │     └──── wakeup ◄── [SLEEPING] ◄──┘  │  sleep, wait, lettura
                                                             │
                                          exit() ──► [ZOMBIE] ──► wait() del padre ──► [UNUSED]
```

`HELD` è lo stato dei processi trattenuti dal "cancello" della shell: con
`job 30 & job 5` vengono rilasciati tutti insieme all'inizio del tick successivo (§5.4).

### 3.4 `fork`, `exec`, `exit`, `wait`

```
 kfork()   allocproc() → nuova struct proc, pid, stack del kernel, tabella vuota
           uvmcopy()   → copia pagina per pagina la memoria del padre
           tf figlio = tf padre, ma a0 = 0   (il figlio vede fork() == 0)
           HELD se il cancello è chiuso, altrimenti RUNNABLE

 kexec()   cerca il programma in progtab, controlla l'intestazione ELF
           tabella nuova: un segmento ELF alla volta (uvmmap + copia)
           stack di 4 pagine con argv; epc = indirizzo di partenza
           sostituisce la tabella vecchia e la libera

 kexit()   gli orfani passano a init; stato ZOMBIE; sveglia il padre
 kwait()   trova un figlio ZOMBIE → copia il codice di uscita → freeproc()
           (la memoria si libera qui: chi esce sta ancora usando la sua tabella)
```

### 3.5 Il primo processo

Il primo processo non nasce con `fork`: lo costruisce a mano `userinit()`
(§2.1, fase 5). `allocproc()` mette `ctx.ra = forkret` e `ctx.sp` = cima dello
stack del kernel; `kexec()` mette nel trapframe `epc` = indirizzo di partenza
del programma, `sp` = stack utente, `a0`/`a1` = `argc`/`argv`.

Quando lo scheduler fa `swtch` verso il nuovo processo, il `ret` finale di
`swtch` salta a `forkret()`, che chiama `usertrapret()`: il kernel **simula il
ritorno da una trap** che non è mai avvenuta (OSTEP lo chiama
"return-from-trap" all'avvio). Ogni figlio creato da `fork` parte nello stesso
modo, con `a0` = 0 nel trapframe.

`init` poi fa `fork()`, il figlio fa `exec("sh")`, e `init` resta per sempre in
`wait()`: adotta gli orfani e, se la shell termina, la riavvia.

### 3.6 Dormire e svegliarsi: `sleep` e `wakeup`

Un processo che deve aspettare non gira a vuoto: chiama `sleep(chan)`, che lo
mette nello stato SLEEPING con `p->chan = chan` e passa la CPU allo scheduler.
`wakeup(chan)` rende di nuovo pronti tutti i processi che dormono su quel
"canale", che è solo un indirizzo usato come etichetta.

| Chi aspetta | Canale | Chi sveglia |
|---|---|---|
| `wait()` del padre | il padre stesso (`p`) | `kexit()` del figlio |
| `sleep(n)` | `&ticks` | `wake_timers()`, a ogni tick, quando `ticks >= wake_at` |
| `read()` dalla console | `&cons_chan` | `console_poll()`, quando arriva una riga intera |

Da questi tre casi nascono gli eventi `BLOCK` e `WAKE` della traccia, e il
comportamento "interattivo" che MLFQ premia (§5.8).

### Come osservarlo

- `ps`: la tabella dei processi; subito dopo l'avvio `init` è `blocked` (in
  `wait`) e `sh` è `run`.
- `forkdemo`: padre e figlio stampano il valore restituito da `fork`; il padre
  stampa sempre per ultimo perché fa `wait`.
- `trace on`, poi un comando qualunque: eventi `SPAWN`, `EXEC`, `EXIT`, `BLOCK`, `WAKE`.
- Homework OSTEP: `process-run.py` (stati) e `fork.py` (albero dei processi).

### Domande di ripasso

1. Il primo processo non è creato da `fork`: come arriva in modalità utente?
2. Perché la memoria di un processo terminato si libera in `wait` e non in `exit`?
3. Che cosa restituisce `fork` se tutti i 32 slot di `procs[]` sono occupati?

<details>
<summary><b>Soluzioni</b></summary>

1. `userinit()` crea la `struct proc` e carica `init` con `kexec()`. Il suo
   `context` ha `ra = forkret`, quindi al primo `swtch` lo scheduler
   "ritorna" in `forkret()`, che chiama `usertrapret()`: questo esegue `sret`
   verso l'indirizzo di partenza del programma.
2. Durante `exit` il processo è ancora in esecuzione e usa la propria tabella
   delle pagine (è quella scritta in `satp`) e il proprio stack del kernel.
   Non può liberarli mentre li sta usando: lo fa il padre in `wait`.
3. -1: `allocproc()` non trova uno slot `UNUSED` e `kfork` fallisce. Gli
   slot si occupano anche con gli zombie: un padre che non chiama mai `wait`
   può esaurirli. (La shell da sola non ci arriva: accetta al massimo 8
   comandi per riga.)

</details>

---

## 4. Limited direct execution (cap. 6)

> **In breve.** OSTEP cap. 6.
> File: `kernel/entry.S`, `kernel/kernelvec.S`, `kernel/trap.c`, `kernel/syscall.c`,
> `user/usys.S`, `kernel/swtch.S`, `kernel/sbi.c`, `kernel/riscv.h`.
> Righe `[boot]`: `sbi`, `kernel`, `trap`, `timer`, `sched`.

### 4.1 L'idea

Il programma gira **direttamente** sulla
CPU, alla massima velocità, ma con dei **limiti**. Ci sono due problemi da
risolvere:

1. **Operazioni riservate:** il programma non deve poter fare I/O, cambiare la
   tabella delle pagine o spegnere la macchina. Gira in U-mode e, quando ha
   bisogno del kernel, fa una trap.
2. **Riprendere la CPU:** il kernel non è in esecuzione mentre gira il
   programma. Come fa a riprendere il controllo se il programma non lo
   restituisce? Con l'interrupt del timer.

### 4.2 Dai concetti di OSTEP a RISC-V e GlassOS

| Concetto in OSTEP | In RISC-V | In GlassOS |
|---|---|---|
| user mode / kernel mode | U-mode / S-mode; la modalità precedente è in `sstatus.SPP` | |
| trap table, impostata all'avvio | registro `stvec`: l'indirizzo dove saltare per **tutte** le trap | `trapinit()` (`kernelvec`), `usertrapret()` (`uservec`) |
| istruzione trap | `ecall` | `user/usys.S` |
| return-from-trap | `sret` | fine di `userret` in `kernelvec.S` |
| numero della chiamata di sistema | registro `a7`; argomenti in `a0`-`a5`; risultato in `a0` | `syscall()` in `syscall.c` |
| kernel stack del processo | | `kstacks[i]`, indirizzo in `trapframe.kernel_sp` |
| salvataggio dei registri nella trap | l'hardware salva **solo** `pc`, causa e modalità | `uservec` salva tutti i 31 registri nel `trapframe` |
| interrupt del timer | `sie.STIE`, richiesta a OpenSBI | `timerinit()`, `clockintr()`, `sbi_set_timer()` |
| context switch | | `swtch.S`, chiamato da `sched()` e `scheduler()` |

### 4.3 I registri di controllo (CSR) coinvolti

| CSR | Chi lo scrive | Contenuto |
|---|---|---|
| `stvec` | kernel | indirizzo del gestore delle trap: `uservec` se si torna in U-mode, `kernelvec` mentre si è nel kernel |
| `sepc` | hardware nella trap, kernel prima di `sret` | il `pc` dove la trap è avvenuta / dove `sret` tornerà |
| `scause` | hardware | il motivo: 8 = `ecall` da U-mode, timer = interrupt (bit alto a 1) + 5, 13/15 = page fault ... |
| `stval` | hardware | informazione extra, per esempio l'indirizzo che ha causato la page fault |
| `sstatus` | entrambi | `SIE`: interrupt abilitati in S-mode; `SPIE`: valore di `SIE` prima della trap; `SPP`: modalità prima della trap (0 = U) |
| `sscratch` | kernel | in U-mode contiene l'indirizzo del `trapframe` del processo |
| `sie` | kernel | quali interrupt sono abilitati; GlassOS accende solo `STIE` (timer) |
| `satp` | kernel | la tabella delle pagine in uso (vedi §6.5) |

Le funzioni `r_sepc()`, `w_stvec()` ... sono in `kernel/riscv.h`: ognuna è una
sola istruzione `csrr` o `csrw`.

### 4.4 Che cosa fa l'hardware, e che cosa no

Quando avviene una trap, la CPU esegue in un colpo solo:

```
 sepc  ← pc                  (dove riprendere)
 scause, stval ← motivo
 sstatus.SPP  ← modalità corrente (U = 0)
 sstatus.SPIE ← sstatus.SIE
 sstatus.SIE  ← 0            (interrupt spenti)
 modalità     ← S
 pc           ← stvec
```

E con `sret`, il contrario:

```
 pc           ← sepc
 modalità     ← sstatus.SPP
 sstatus.SIE  ← sstatus.SPIE
```

Tutto il resto lo fa il software. In particolare **la CPU non salva nessun
registro generale e non cambia stack**: in x86, come descritto da OSTEP, una
parte di questo lavoro la fa l'hardware; in RISC-V se ne occupa `uservec`.

### 4.5 Viaggio di una chiamata di sistema, istruzione per istruzione

**1. Il programma (U-mode).** `write(1, "ciao", 4)` è una normale chiamata di
funzione: il compilatore mette gli argomenti in `a0`, `a1`, `a2` e salta a
`write`, definita in `user/usys.S`:

```asm
write: li a7, SYS_write    # numero della chiamata di sistema
       ecall               # trap: la CPU passa in S-mode e salta a stvec
       ret                 # si arriva qui dopo sret, con il risultato in a0
```

**2. `uservec` (`kernel/kernelvec.S`), ancora con i registri del programma.**
Il problema: per salvare i registri serve un registro che contenga
l'indirizzo dove salvarli, ma tutti i registri contengono valori del
programma. La soluzione è `sscratch`, preparato in anticipo con l'indirizzo
del `trapframe`:

```asm
uservec:
    csrrw a0, sscratch, a0   # scambio: a0 = &trapframe, sscratch = a0 dell'utente
    sd ra, 0(a0)             # salva ra, sp, gp, ... t6 negli offset del trapframe
    sd sp, 8(a0)
    ...
    csrr t0, sscratch        # recupera l'a0 originale
    sd t0, 72(a0)
    ld sp, 256(a0)           # sp = trapframe.kernel_sp: ora siamo sullo stack del kernel
    call usertrap
```

Gli offset (0, 8, ..., 248 = `epc`, 256 = `kernel_sp`) devono coincidere con
l'ordine dei campi di `struct trapframe` in `proc.h`: il commento lì avverte di non cambiarlo.

**3. `usertrap()` (`kernel/trap.c`), in C sullo stack del kernel.**

```c
w_stvec((uint64)kernelvec);   // da qui in poi, una trap andrebbe a kernelvec
p->tf.epc = r_sepc();         // dove era il programma
if (r_scause() == SCAUSE_ECALL_U) {
  p->tf.epc += 4;             // al ritorno, salta l'istruzione ecall
  syscall();
} ...
usertrapret();
```

- `stvec` cambia per primo: `uservec` presume che `sscratch` contenga il
  trapframe, cosa che nel kernel non è più vera.
- `sepc` viene copiato nel trapframe perché il processo potrebbe cedere la
  CPU (per esempio con `sleep`) e un altro processo sovrascriverebbe `sepc`.
- `+4`: senza, il programma rieseguirebbe `ecall` all'infinito.

**4. `syscall()` (`kernel/syscall.c`).** Legge il numero da `tf->a7` e gli
argomenti da `tf->a0`, `tf->a1` ...: sono i valori salvati da `uservec`. Per
`SYS_write` chiama `sys_write`, che copia il buffer con `copyin` (§6.8) e lo
scrive sulla UART. Il risultato va in `tf->a0`, che `userret` caricherà in `a0`.

**5. `usertrapret()` (`kernel/trap.c`), il ritorno.**

```c
intr_off();                       // nessun interrupt mentre si preparano i CSR
w_stvec((uint64)uservec);         // la prossima trap arriverà da U-mode
w_sscratch((uint64)&p->tf);       // per il prossimo csrrw di uservec
x = r_sstatus();
x &= ~SSTATUS_SPP;                // sret tornerà in U-mode
x |= SSTATUS_SPIE;                // con gli interrupt abilitati
w_sstatus(x);
w_sepc(p->tf.epc);                // dove riprendere
userret(&p->tf);
```

**6. `userret` (`kernel/kernelvec.S`).** Ricarica tutti i registri dal
trapframe, `a0` per ultimo perché contiene l'indirizzo del trapframe, ed
esegue `sret`. La CPU torna in U-mode all'istruzione dopo `ecall`.

Riassunto:

```
 U  user/usys.S      li a7, SYS_write ; ecall
 ─────────────────── la CPU passa in S-mode e salta a stvec = uservec ─────────
 S  kernelvec.S      uservec: salva i registri nel trapframe, passa allo stack del kernel
    trap.c           usertrap: scause = 8 (ecall dall'utente) → epc += 4
    syscall.c        syscall: legge a7 → sys_write → copyin + uart_putc
    trap.c           usertrapret: stvec = uservec, sscratch = trapframe, sepc = epc
    kernelvec.S      userret: ricarica i registri ; sret
 ─────────────────── la CPU torna in U-mode, all'istruzione dopo ecall ────────
 U  il risultato è in a0
```

### 4.6 Il timer: come il kernel riprende la CPU

**Preparazione.** `timerinit()` chiede a OpenSBI il primo interrupt tra 10 ms
(`sbi_set_timer(r_time() + TIMEBASE / TICK_HZ)`, cioè 100 000 cicli del timer
da 10 MHz) e accende `STIE` in `sie`. Il kernel non può programmare il timer
da solo: il registro di confronto è accessibile solo in M-mode, quindi
`sbi_set_timer` fa una `ecall` verso OpenSBI (estensione SBI "TIME"). Quando il
momento arriva, OpenSBI segnala alla modalità S un interrupt del timer.

**Quando può arrivare.** Gli interrupt sono abilitati (`SIE` = 1) solo in due
situazioni:
- mentre gira un programma utente: `usertrapret` mette `SPIE` = 1, e `sret` lo copia in `SIE`;
- nel ciclo idle dello scheduler (`intr_on()` dopo `wfi`), quando nessuno è pronto.

In tutto il resto del codice del kernel `SIE` è 0: una trap lo spegne in
automatico e nessuno lo riaccende. Per questo il kernel non viene mai
interrotto a metà di una sua operazione.

**Che cosa succede a ogni tick.** L'hardware entra in `uservec` come per una
chiamata di sistema; `usertrap` trova `scause` = timer e fa:

```c
clockintr();                       // nuovo interrupt tra 10 ms, ticks++, sveglia chi dorme
p->runtime++;
int preempt = policy->tick(p);     // la politica decide: 1 = togli la CPU
if (preempt)
  yield(ENQ_PREEMPT);              // p torna in coda, sched() → swtch → scheduler
usertrapret();                     // eseguito quando p tornerà in esecuzione
```

Qui `epc` **non** aumenta di 4: il programma è stato interrotto prima di
eseguire l'istruzione a `sepc` e deve eseguirla al ritorno.

```
 U  il programma sta calcolando
 ─────────────────── interrupt del timer → uservec ────────────────────────────
 S  usertrap: scause = timer
      clockintr():   riprogramma il timer, ticks++,
                     rilascia i job trattenuti, legge la tastiera,
                     sveglia chi ha finito sleep, boost MLFQ
      p->runtime++
      policy->tick(p) == 1 ?  ──sì──►  yield(): p in coda, sched() → scheduler
                     │ no
      usertrapret → il programma riprende da dove era stato interrotto
```

### 4.7 Il context switch

Quando la politica decide di togliere la CPU (o il processo si blocca), il
kernel deve passare a un altro processo. Lo fa `swtch`, in `kernel/swtch.S`:
salva 14 registri nel `context` del vecchio, carica quelli del nuovo e fa `ret`.
Siccome `ra` e `sp` sono cambiati, quel `ret` continua nel codice dell'altro
processo.

GlassOS non passa mai direttamente da un processo all'altro: passa sempre per
il ciclo dello scheduler, che gira sul suo stack (`stack0`).

```
 processo A (nel kernel)          scheduler (stack0)                processo B
 ───────────────────────          ──────────────────                ──────────
 yield() / sleep() / exit()
 sched():
   swtch(&A->ctx, &cpu.ctx) ───►  ritorna dal suo swtch
                                  kvmuse(kernel_pt)
                                  p = policy->pick()   → B
                                  kvmuse(B->pagetable)  (+ sfence.vma)
                                  swtch(&cpu.ctx, &B->ctx) ───────►  ritorna dal
                                                                     suo swtch
```

**Due insiemi di registri salvati.** Come spiega OSTEP commentando la
Figura 6.3, un cambio di processo provocato dal timer salva i registri due volte:

| | `trapframe` | `context` |
|---|---|---|
| Quando si salva | il programma entra nel kernel (trap) | il kernel cede la CPU (`swtch`) |
| Chi lo salva | `uservec` in `kernelvec.S` | `swtch` in `swtch.S` |
| Quanti registri | tutti i 31 + `epc` (dove riprendere) | 14 (`ra`, `sp`, `s0`-`s11`) |
| A cosa serve | tornare al programma utente | tornare dentro il kernel, dove si era fermato |

### 4.8 Il protocollo completo, come nella Figura 6.3 di OSTEP

Il processo A viene interrotto dal timer e la CPU passa al processo B:

| Hardware | Kernel (S-mode) | Programma (U-mode) |
|---|---|---|
| | **all'avvio:** `trapinit` scrive `stvec`; `timerinit` chiede il primo tick | |
| | crea A (`allocproc`, `kexec`); `scheduler` sceglie A, `swtch` → `forkret` → `usertrapret` → `userret` → `sret` | |
| modalità ← U, `pc` ← `sepc` | | A esegue |
| **interrupt del timer:** `sepc` ← `pc`, `SPP` ← U, `SIE` ← 0, modalità ← S, `pc` ← `stvec` | | |
| | `uservec` salva i registri di A in `A->tf`, passa allo stack del kernel di A | |
| | `usertrap` → `clockintr`; `policy->tick(A)` = 1 → `yield` | |
| | `swtch(&A->ctx, &cpu0.ctx)`: salva i registri del kernel di A, riprende lo scheduler | |
| | `scheduler`: `pick` → B; `kvmuse(B->pagetable)`; `swtch(&cpu0.ctx, &B->ctx)` | |
| | B riprende dentro la **sua** `usertrap`, dove si era fermato → `usertrapret` → `userret` → `sret` | |
| modalità ← U, `pc` ← `sepc` di B | | B esegue |

Ci sono due salvataggi di registri, come in OSTEP: il **trapframe** (registri
utente, salvati da `uservec`) e il **context** (registri del kernel, salvati
da `swtch`). Vedi la tabella nel §4.7.

### 4.9 Le eccezioni: la protezione in azione

Se il programma fa qualcosa di vietato (istruzione illegale, accesso a una
pagina senza bit `U`, scrittura sul codice), la CPU fa una trap con
`scause` = 2, 12, 13 o 15. `usertrap` non ha un caso per queste cause, quindi:

```
[kernel] pid 5 (prog): store page fault, sepc=0x40001010 stval=0x80200000: process killed
```

e chiama `kexit(-1)`. Il kernel resta in piedi e la shell riceve il codice di
uscita da `wait`. È la risposta di OSTEP alla domanda "che cosa succede se un
processo prova a fare qualcosa che non deve".

### 4.10 `kernelvec`: le trap dentro il kernel

`kernelvec` gestisce le trap che arrivano mentre si è già in S-mode. In
GlassOS succede solo nel ciclo idle dello scheduler, l'unico punto del kernel
con gli interrupt accesi. Salva i registri temporanei sullo stack corrente,
chiama `kerneltrap()` (che gestisce solo il timer: qualunque altra causa è un
bug del kernel e produce un `panic`), ripristina e fa `sret`.

### Come osservarlo

- `cpu A 3 & cpu B 3 & cpu C 3`: le lettere si alternano. Una sola CPU, tre
  programmi che credono di averla tutta: è la virtualizzazione del capitolo 2,
  resa possibile dal timer.
- `trace on`, poi `sched rr q=1` e `job 3 & job 3`: gli eventi `PREEMPT` sono
  gli interrupt del timer che tolgono la CPU, i `RUN` i context switch.
- `make qemu-gdb` e, in un altro terminale, gdb con un breakpoint su `swtch`
  o su `usertrap`: si vedono `sepc`, `scause` e i registri cambiare.

### Domande di ripasso

1. Qual è la differenza tra `trapframe` e `context`? Chi salva ciascuno?
2. Perché `usertrap` aggiunge 4 a `epc` per le chiamate di sistema ma non per il timer?
3. Perché `uservec` comincia con `csrrw a0, sscratch, a0` invece di salvare subito i registri?
4. Perché `usertrap` come prima cosa scrive `kernelvec` in `stvec`?
5. Perché nel blocco 1 non servono lock?

<details>
<summary><b>Soluzioni</b></summary>

1. Il `trapframe` contiene tutti i registri del programma utente e lo salva
   `uservec` quando il programma entra nel kernel. Il `context` contiene solo
   i 14 registri callee-saved del kernel e lo salva `swtch` quando il kernel
   cede la CPU a un altro processo.
2. Dopo una chiamata di sistema il programma deve riprendere dall'istruzione
   **successiva** a `ecall` (ogni istruzione è lunga 4 byte). Con il timer il
   programma è stato interrotto a metà del lavoro e deve rieseguire proprio
   l'istruzione che non aveva ancora eseguito.
3. Per salvare i registri serve un registro che contenga l'indirizzo del
   trapframe, ma tutti e 31 contengono valori del programma che non si
   possono perdere. `csrrw` scambia in un'unica istruzione `a0` con
   `sscratch`, dove `usertrapret` aveva messo l'indirizzo del trapframe: ora
   `a0` punta al trapframe e il vecchio `a0` è al sicuro in `sscratch`.
4. Perché `uservec` vale solo per le trap che arrivano da U-mode: presume che
   `sscratch` contenga il trapframe e che si debba cambiare stack. Se nel
   kernel avvenisse una trap con `stvec` ancora uguale a `uservec`, il kernel
   sovrascriverebbe il trapframe con i propri registri. `kernelvec` invece
   salva sullo stack corrente.
5. C'è una sola CPU, e il kernel gira con gli interrupt spenti, tranne nel
   ciclo idle dello scheduler, dove non tocca strutture condivise. Quindi due
   esecuzioni del codice del kernel non possono mai sovrapporsi. Nel blocco 3,
   con più CPU, questa garanzia sparisce.

</details>

---

## 5. Lo scheduling (cap. 7-9)

> **In breve.** OSTEP cap. 7 (scheduling), 8 (MLFQ), 9 (lottery).
> File: `kernel/sched.h`, `kernel/sched.c`, `kernel/sched_fifo.c`, `kernel/sched_sjf.c`,
> `kernel/sched_rr.c`, `kernel/sched_mlfq.c`, `kernel/sched_lottery.c`; `user/sh.c`
> (il cancello e l'oracolo); `tools/gantt.py` (le metriche).
> Riga `[boot]`: `sched`.

### 5.1 L'idea: meccanismo e politica

OSTEP separa il **meccanismo** (come si passa da un processo all'altro: trap,
timer, context switch, §4) dalla **politica** (chi deve girare adesso). GlassOS
rende questa separazione letterale: il ciclo dello scheduler e il gestore del
timer non sanno niente di FIFO o MLFQ. Chiedono tutto a una politica, che è un
"plugin" in un file a sé e si può cambiare mentre il sistema gira.

Le politiche si confrontano con le metriche del capitolo 7, calcolate da
`tools/gantt.py` a partire dalla traccia del kernel (§5.11):
- **turnaround** = fine − arrivo;
- **risposta** = prima esecuzione − arrivo;
- **attesa** = tempo passato in coda, pronto ma senza CPU.

### 5.2 L'interfaccia dei plugin

```c
struct sched_policy {                          // kernel/sched.h
  const char *name;
  void (*init)(void);                          // svuota le code
  void (*enqueue)(struct proc *p, int why);    // p diventa pronto
  struct proc *(*pick)(void);                  // sceglie il prossimo e lo toglie dalla coda
  int (*tick)(struct proc *cur);               // a ogni tick: 1 = togli la CPU a cur
  void (*global_tick)(void);                   // opzionale: a ogni tick (boost di MLFQ)
};
```

Chi chiama ogni funzione:

| Funzione | Chiamata da | Quando |
|---|---|---|
| `init` | `sched_init`, `sched_set` | all'avvio e a ogni cambio di politica |
| `enqueue(p, why)` | `make_runnable`, `yield`, `sched_set` | un processo diventa pronto; `why` dice perché: `ARRIVE` (nuovo), `WAKE` (tornato da I/O), `PREEMPT` (gli è stata tolta la CPU), `YIELD` (l'ha ceduta), `REQUEUE` (cambio di politica) |
| `pick` | `scheduler` | ogni volta che la CPU è libera |
| `tick(cur)` | `usertrap`, a ogni interrupt del timer | se restituisce 1, `usertrap` chiama `yield` |
| `global_tick` | `clockintr`, a ogni tick | solo MLFQ, per il boost |

Le politiche disponibili sono in `policies[]` (`kernel/sched.c`); `policy`
punta a quella attiva. `sched_set()` cambia politica: chiama `init` e rimette in
coda, in ordine di pid, i processi pronti (`ENQ_REQUEUE`).

### 5.3 Le code

```c
struct pqueue { struct proc *head, *tail; int n; };   // kernel/sched.h
```

È una coda FIFO **intrusiva**: il collegamento sta dentro il processo stesso
(`p->qnext`), quindi mettere in coda non alloca memoria. Le operazioni sono
`q_push` (in fondo), `q_pop` (dalla testa) e `q_remove` (da un punto qualunque,
per SJF e lottery). FIFO, SJF, RR e lottery hanno una coda; MLFQ ne ha una per
livello (`mq[8]`).

### 5.4 Arrivare insieme: il cancello e lo stato HELD

Nei simulatori di OSTEP tutti i job arrivano a t = 0. In un sistema vero, con
`job 30 & job 5 & job 5` la shell crea i figli uno dopo l'altro, e il primo
comincerebbe a girare prima che esista il secondo. Per riprodurre gli esempi del
libro GlassOS usa un **cancello**:

1. la shell chiude il cancello: `sysctl(SC_GATE, 1)`;
2. fa i `fork`: i figli nascono nello stato **HELD**, fuori da ogni coda; per
   ognuno la shell dichiara la durata (l'oracolo, §5.6) e i biglietti (§5.9);
3. riapre il cancello: `sysctl(SC_GATE, 0)` imposta solo `release_pending`;
4. al **tick successivo** `clockintr()` chiama `release_held()`: stampa
   l'evento `BATCH` e mette in coda i figli in ordine di pid, tutti con lo
   stesso tempo di arrivo.

Il rilascio aspetta il tick perché, se avvenisse a metà di un tick, il primo
job verrebbe conteggiato per un tick intero di CPU usandone solo una parte.
`batch_t0` ricorda il tick di inizio dell'esperimento: serve al boost di MLFQ.

### 5.5 FIFO (cap. 7.3)

`kernel/sched_fifo.c`, 13 righe. Una coda; `pick` prende la testa; `tick`
restituisce sempre 0, quindi nessun processo viene mai interrotto dal timer.
Lascia la CPU solo quando finisce o si blocca.

Con `job 30 & job 5 & job 5` i due job corti aspettano tutto il job lungo:
è il **convoy effect**. Turnaround medio 35,00, risposta media 21,67.

### 5.6 SJF e STCF (cap. 7.4-7.5)

`kernel/sched_sjf.c`. Entrambe usano `remaining(p) = p->hint - p->runtime`, il
lavoro che resta.
- **SJF:** `pick` scorre la coda e sceglie il job con meno lavoro (a parità,
  il primo in coda). `tick` restituisce 0: una volta partito, il job non viene
  interrotto.
- **STCF:** stesso `pick`, ma `tick` controlla a ogni tick se in coda c'è un
  job con meno lavoro rimasto di quello in esecuzione; se sì, gli toglie la CPU.

**L'oracolo.** Un sistema reale non conosce la durata dei job, e il capitolo 7
lo dice chiaramente. Qui la dichiara la shell: per `job 30` passa 30, per
`iojob C I R` passa C × R, con `sysctl(SC_HINT, pid, durata)`. Un job senza
durata va in fondo.

Con gli stessi job di FIFO il turnaround medio scende a 18,33: i corti
finiscono a 5 e 10, il lungo comunque a 40.

### 5.7 Round robin (cap. 7.7)

`kernel/sched_rr.c`, 22 righe. `tick` incrementa `cur->slice_used`; quando
arriva al quanto (`sp.quantum`) e qualcun altro è in coda, restituisce 1 e il
processo torna in fondo alla coda (`ENQ_PREEMPT`). Se nessuno aspetta, il quanto
ricomincia senza context switch.

Con `sched rr q=1` e `job 20 & job 20 & job 20`: risposta media 1,00 (tutti
partono subito), turnaround medio 59,00 (tutti finiscono alla fine). È il
compromesso tra le due metriche.

**I burst dichiarati.** `job 20` chiama `burn(20)`, che dichiara al kernel
"sto per usare 20 tick" con `sysctl(SC_BURST, 20)`. Quando il processo arriva
esattamente alla fine del burst, `usertrap` non gli toglie la CPU: entro pochi
microsecondi chiamerà `exit` o farà I/O. Senza questa accortezza il job verrebbe
interrotto sul suo ultimo tick, e RR con quanto 1 darebbe 60 invece di 59 come
nel simulatore.

### 5.8 MLFQ (cap. 8)

`kernel/sched_mlfq.c`, 90 righe. Una coda per livello, dal livello 0 (priorità
massima) a `levels − 1`. Ogni processo ha `level`, `level_used` (tempo usato a
quel livello) e `slice_used` (tempo usato nel quanto corrente). Le cinque regole
del libro corrispondono a punti precisi del codice:

| Regola | Dove |
|---|---|
| 1. priorità più alta vince | `pick` scorre i livelli dallo 0; `tick` toglie la CPU se un livello più alto ha qualcuno in coda |
| 2. stessa priorità: round robin | `tick`: quanto finito e qualcuno allo stesso livello → 1 |
| 3. un job nuovo entra al livello 0 | `enqueue` con `ENQ_ARRIVE` |
| 4. allotment esaurito → scende di un livello | `tick`: `level_used >= quantum × allot` → `level++`, evento `PRIO` |
| 5. ogni `boost` tick tutti tornano al livello 0 | `global_tick`, evento `BOOST` |

**La regola 4 "imbrogliabile".** Con `stay=1` si usa la regola originale (4a/4b
del libro): un processo che si blocca per I/O prima di finire l'allotment lo
ricomincia da capo (`enqueue` con `ENQ_WAKE` azzera `level_used`). Un job che fa
I/O spesso resta così al livello 0 per sempre e, se ce ne sono due, il job lungo
non riceve mai la CPU: è la **starvation** delle figure 8.4-8.6. Con `stay=0`
(il default) l'allotment si consuma anche attraverso più turni.

**Il boost** è contato dall'inizio dell'esperimento (`batch_t0`), non
dall'avvio della macchina, come nel simulatore `mlfq.py`.

### 5.9 Lottery (cap. 9)

`kernel/sched_lottery.c`, 56 righe. Ogni processo ha `tickets` biglietti (100
di default; la shell li cambia con `t=300 job 40`). A ogni decisione `pick`:

1. somma i biglietti dei processi in coda (`total`);
2. estrae `winner = rnd() % total`, con un generatore xorshift a 64 bit
   inizializzato dal seme (`seed=`);
3. scorre la coda sommando i biglietti finché la somma supera `winner`: quel
   processo vince (evento `LOTTERY`).

`tick` funziona come in RR: a fine quanto si estrae di nuovo. Con lo stesso
seme le estrazioni sono identiche, quindi gli esperimenti sono ripetibili.
L'**unfairness** U = (fine del primo job) / (fine del secondo) misura quanto è
equa la divisione: si avvicina a 1 con job più lunghi.

### 5.10 I parametri: `sysctl`

Invece di aggiungere una chiamata di sistema per ogni parametro, GlassOS ne usa
una sola con una chiave (`SC_*` in `include/syscall.h`). I comandi `sched`,
`trace` e la sintassi `t=300 job ...` della shell passano tutti da qui.

| Chiave | Argomenti | Effetto |
|---|---|---|
| `SC_POLICY` | `a` = politica (`SP_FIFO` ... `SP_LOTTERY`) | cambia politica; le code si ricostruiscono |
| `SC_QUANTUM` | `a` = tick | quanto di tempo (RR, MLFQ, lottery) |
| `SC_ALLOT` | `a` = quanti | allotment di MLFQ per livello |
| `SC_BOOST` | `a` = tick (0 = mai) | periodo del boost di MLFQ |
| `SC_LEVELS` | `a` = numero | code di MLFQ |
| `SC_STAY` | `a` = 0 o 1 | 1 = vecchia regola 4 di MLFQ, "imbrogliabile" |
| `SC_SEED` | `a` = seme | generatore casuale della lottery |
| `SC_TICKETS` | `a` = pid, `b` = biglietti | biglietti della lottery |
| `SC_HINT` | `a` = pid, `b` = durata | l'"oracolo" di SJF e STCF |
| `SC_BURST` | `a` = tick | burst dichiarato dal processo (§5.7) |
| `SC_GATE` | `a` = 0 o 1 | il cancello della shell: trattiene i nuovi processi (HELD) |
| `SC_TRACE` | `a` = 0 o 1 | accende o spegne le righe `@` |
| `SC_SHOW` | | stampa la configurazione dello scheduler |

### 5.11 Misurare: la traccia e `gantt.py`

Con `trace on` il kernel chiama `trace()` in ogni punto di decisione e stampa
righe nel formato `@ t=<tick> cpu=0 EVENTO chiave=valore`. Questo è un estratto
reale di `sched sjf` seguito da `job 30 & job 5 & job 5`:

```
@ t=3 cpu=0 BATCH n=3                        la shell apre il cancello
@ t=3 cpu=0 ARRIVE pid=3 name=sh tickets=100  arrivano i tre job (non hanno
@ t=3 cpu=0 ARRIVE pid=4 name=sh tickets=100  ancora fatto exec, quindi si
@ t=3 cpu=0 ARRIVE pid=5 name=sh tickets=100  chiamano ancora "sh")
@ t=3 cpu=0 BLOCK pid=2 why=wait             la shell aspetta i figli
@ t=3 cpu=0 RUN pid=4 level=0                SJF sceglie pid 4, uno dei job da 5
@ t=3 cpu=0 EXEC pid=4 name=job args=5
@ t=8 cpu=0 EXIT pid=4 status=0 runtime=5    finito dopo 5 tick di CPU
@ t=8 cpu=0 WAKE pid=2
@ t=8 cpu=0 RUN pid=5 level=0                l'altro job da 5
```

| Evento | Dove nasce | Significato |
|---|---|---|
| `POLICY` | `sched_set`, `trace on` | politica e parametri attivi |
| `BATCH` | `release_held` | il cancello si apre: inizia un esperimento |
| `SPAWN`, `EXEC`, `EXIT` | `kfork`, `kexec`, `kexit` | ciclo di vita |
| `ARRIVE` | `make_runnable` | un processo entra per la prima volta in coda |
| `RUN` | `scheduler` | un processo riceve la CPU |
| `PREEMPT` / `YIELD` | `yield` | perde la CPU / la cede |
| `BLOCK` / `WAKE` | `sleep` / `make_runnable` | si blocca / torna pronto |
| `PRIO`, `BOOST` | MLFQ | cambio di livello, boost |
| `LOTTERY` | lottery | biglietto vincente |

`tools/gantt.py` legge queste righe, ricostruisce per ogni job gli intervalli
in cui era in esecuzione, pronto o bloccato, disegna il diagramma di Gantt (ASCII
e HTML) e calcola risposta, turnaround e attesa. In fondo stampa il comando
equivalente del simulatore di OSTEP, così ogni numero si può verificare. Ogni
valore viene da un evento reale del kernel, non da un modello.

### Come osservarlo

- `sched fifo` (oppure `sjf`, `stcf`, `rr q=1`, `mlfq levels=3 q=2 allot=2`,
  `lottery q=1 seed=42`), poi `trace on` e `job 30 & job 5 & job 5`.
- Le demo: `make demo D=demos/fifo-sjf.txt`, `rr.txt`, `mlfq.txt`,
  `lottery.txt`, o tutto insieme con `block1-tour.txt`; i grafici sono in
  `out/<demo>.html`.
- Homework OSTEP: `scheduler.py`, `mlfq.py`, `lottery.py`. Il README riporta
  il confronto numero per numero.

### Domande di ripasso

1. In quale funzione una politica decide di togliere la CPU a un processo? E chi la chiama?
2. Perché il cancello rilascia i job al tick successivo invece che subito?
3. Con `stay=1`, come fa un job che fa I/O spesso a non scendere mai di livello?
4. Perché SJF ha bisogno dell'"oracolo", e perché un sistema reale non può averlo?
5. Perché l'unfairness della lottery si avvicina a 1 quando i job sono più lunghi?

<details>
<summary><b>Soluzioni</b></summary>

1. Nella funzione `tick` della politica (per esempio `tick` in
   `sched_rr.c`). La chiama `usertrap` in `trap.c` a ogni interrupt del timer;
   se restituisce 1, `usertrap` chiama `yield()`.
2. Se i job venissero rilasciati a metà di un tick, il primo a girare
   verrebbe interrotto dal timer dopo una frazione di tick, ma `runtime`
   conterebbe un tick intero. I tempi non coinciderebbero più con quelli dei
   simulatori, dove tutto avviene a tick interi.
3. Si blocca per I/O prima di esaurire l'allotment; al risveglio `enqueue`
   (con `ENQ_WAKE` e `stay=1`) azzera `level_used`, quindi l'allotment
   ricomincia e la condizione della regola 4 non si verifica mai.
4. SJF sceglie in base alla durata, che si conosce solo dopo che il job è
   finito. Un sistema reale può solo stimarla dal passato, ed è proprio quello
   che fa MLFQ. In GlassOS la durata la dichiara la shell.
5. La lottery è giusta solo in media: su pochi quanti il caso pesa molto, su
   molti quanti la quota di CPU di ogni job si avvicina alla sua quota di
   biglietti (legge dei grandi numeri), e i due job finiscono quasi insieme.

</details>

---

## 6. La memoria (cap. 13, 17-20)

> **In breve.** OSTEP cap. 13 (spazi di indirizzamento), 17 (free list), 18-20 (paginazione).
> Righe `[boot]`: `kernel`, `kalloc`, `vm`, `proc`.

### 6.1 L'idea

Nel blocco 1 la memoria è volutamente minima: c'è quello che serve perché ogni
processo abbia il proprio spazio di indirizzamento e `fork` funzioni. Tre
livelli: la RAM fisica divisa in pagine da 4 KB (una free list), le tabelle
delle pagine Sv39 dell'hardware RISC-V, e lo spazio virtuale di ogni processo,
dove il kernel è sempre mappato ma inaccessibile. Il blocco 2 renderà tutto
questo osservabile.

File coinvolti:

| File | Che cosa fa per la memoria |
|---|---|
| `kernel/kernel.ld` | decide dove stanno codice, dati e `.bss` del kernel; definisce `end` |
| `kernel/entry.S` | azzera la `.bss`, prepara lo stack di avvio `stack0` |
| `kernel/param.h` | `PHYSTOP` (fine della RAM), `USER_BASE`, `USER_TOP`, `USTACK_PAGES` |
| `kernel/riscv.h` | bit delle PTE (`PTE_V`, `PTE_R` ...), macro `PX`, `PA2PTE`, `MAKE_SATP` |
| `kernel/kalloc.c` | allocatore di pagine fisiche: `kinit`, `kalloc`, `kfree` |
| `kernel/vm.c` | tabelle delle pagine Sv39: `kvminit`, `walk`, `uvmcreate`, `uvmmap`, `uvmcopy`, `uvmfree`, `copyin`, `copyout` |
| `kernel/exec.c` | costruisce lo spazio di un programma: segmenti ELF, stack, `argv` |
| `kernel/proc.c` | stack del kernel di ogni processo (`kstacks`), `allocproc`, `freeproc` |

### 6.2 La RAM fisica, chi la usa

QEMU con `-m 128M` mette la RAM da `0x80000000` a `0x88000000` (`PHYSTOP`).
Carica `kernel.elf` agli indirizzi scritti nel file ELF, cioè quelli decisi da
`kernel/kernel.ld`. I valori qui sotto sono quelli della build attuale
(si leggono nella riga `[boot] kernel` o con `nm build/kernel.elf`):

| Indirizzi | Contenuto | Dimensione |
|---|---|---|
| `0x80000000`-`0x8005ffff` | OpenSBI: codice e dati del firmware, protetti (vedi sotto) | 384 KB |
| `0x80200000` | `.text`: codice del kernel, `_entry` per primo | 14 KB |
| `0x80204000` | `.rodata`: costanti del kernel **e i file ELF dei programmi utente** (`build/userprogs.S`), con la tabella `progtab` | 193 KB |
| `0x80235000` | `.data`: variabili globali inizializzate | < 1 KB |
| `0x80236000` | `.bss`: `kstacks` (32 stack da 8 KB = 256 KB), `procs[32]`, `stack0` (16 KB) | 292 KB |
| `0x8027f000` = `end` | **inizio della memoria libera**, fino a `PHYSTOP` | 32129 pagine (125,5 MB) |

All'avvio OpenSBI stampa le regioni che protegge con la PMP (Physical Memory
Protection), per esempio:

```
Domain0 Region01 : 0x0000000080040000-0x000000008005ffff M: (R,W) S/U: ()
Domain0 Region02 : 0x0000000080000000-0x000000008003ffff M: (R,X) S/U: ()
Domain0 Next Address : 0x0000000080200000
```

`S/U: ()` significa che dalla modalità S e U quelle pagine non si possono
né leggere né scrivere: anche il kernel è "ospite" del firmware.

Il quadro completo, fisico e virtuale:

```
 RAM fisica                          Spazio di ogni processo (virtuale)
 0x88000000 ┌───────────────────┐    0x80000000 ┌───────────────────┐
            │ pagine libere     │               │ stack (4 pagine)  │
            │ (free list di     │    0x7fffc000 ├───────────────────┤
            │ kalloc, ~125 MB)  │               │ (non mappato)     │
        end ├───────────────────┤               ├───────────────────┤
            │ kernel, programmi │               │ dati, costanti,   │
            │ ELF, stack del    │               │ codice            │
            │ kernel            │    0x40001000 ├───────────────────┤
 0x80200000 ├───────────────────┤               │ (pagina vuota)    │
            │ OpenSBI           │    0x40000000 └───────────────────┘
 0x80000000 └───────────────────┘
                                                + il kernel (RAM e dispositivi),
                                                  mappato senza bit U
```

### 6.3 Passo 1: la `.bss` e lo stack di avvio (`entry.S`)

Quando OpenSBI salta a `_entry` la paginazione è spenta: ogni indirizzo è un
indirizzo fisico. Prima di eseguire C servono due cose:

1. **azzerare la `.bss`**, da `__bss_start` a `__bss_end`. Il C presume che le
   variabili globali senza inizializzatore valgano 0: la `freelist` di
   `kalloc`, lo stato `UNUSED` (= 0) di tutti i `procs[]`, `ticks`...
   Nessuno l'ha fatto al posto nostro.
2. **uno stack**: `sp = stack0_top`, 16 KB riservati nella `.bss` stessa.
   Lo usano `main` e poi il ciclo dello scheduler per tutta la vita del sistema.

Gli stack del kernel dei processi **non si allocano**: sono un array statico
`kstacks[NPROC][8192]` in `proc.c`, e `allocproc()` assegna al processo
`i` lo stack `kstacks[i]`.

### 6.4 Passo 2: la free list delle pagine fisiche (`kalloc.c`)

```c
struct run { struct run *next; };   // sta DENTRO la pagina libera
static struct run *freelist;

void kinit(void) {
  for (p = PGROUNDUP(end); p + PGSIZE <= PHYSTOP; p += PGSIZE)
    kfree((void *)p);               // 32129 volte
}
```

- Non serve memoria aggiuntiva per sapere quali pagine sono libere: i primi
  8 byte di ogni pagina libera contengono il puntatore alla successiva
  (OSTEP cap. 17, "embedding a free list").
- `kfree` inserisce in testa, `kalloc` toglie dalla testa: è una pila (LIFO).
  Siccome `kinit` libera le pagine in ordine crescente, la prima pagina data
  da `kalloc` è l'ultima della RAM, `0x87fff000`, e poi si scende.
- `kalloc` **azzera** ogni pagina che consegna. Serve a tre cose: una tabella
  delle pagine nuova ha tutte le voci non valide; la `.bss` di un programma
  parte da zero senza codice apposta; un processo non può leggere i dati
  lasciati da un processo terminato.
- `kfree` controlla che l'indirizzo sia allineato e dentro `[end, PHYSTOP)`:
  un errore qui diventa subito un `panic` invece di una corruzione silenziosa.

Da notare: OpenSBI passa al kernel il device tree in `a1` (`Next Arg1` =
`0x87e00000`, in cima alla RAM). GlassOS non lo legge, perché conosce gli
indirizzi della macchina da `param.h`, quindi tratta anche quella zona come
libera e prima o poi la sovrascrive.

### 6.5 Passo 3: la tabella delle pagine del kernel e Sv39 (`vm.c`)

**Come traduce Sv39.** Un indirizzo virtuale usa 39 bit: tre indici da 9 bit e
uno scostamento da 12 bit. Ogni tabella è una pagina da 4 KB con 512 voci (PTE)
da 8 byte.

```
 VA 0x40001000 = │ VPN[2]=1 │ VPN[1]=0 │ VPN[0]=1 │ offset 0x000 │
                    9 bit      9 bit      9 bit      12 bit

 satp ─► radice ──[1]──► tabella L1 ──[0]──► tabella L0 ──[1]──► pagina fisica
         [0] dispositivi  (foglia: gigapagina da 1 GB)
         [2] RAM          (foglia: gigapagina da 1 GB)
```

Una PTE contiene il numero della pagina fisica (`PA2PTE(pa)` = `pa >> 12 << 10`)
e 10 bit di flag:

| Bit | Nome | Significato |
|---|---|---|
| 0 | `V` | voce valida |
| 1, 2, 3 | `R`, `W`, `X` | lettura, scrittura, esecuzione. **Se sono tutti 0 la voce punta alla tabella del livello sotto**; se almeno uno è 1 è una foglia |
| 4 | `U` | accessibile dalla modalità utente |
| 6, 7 | `A`, `D` | usata, modificata: GlassOS li mette subito a 1, così l'hardware non deve aggiornarli |

`PX(level, va)` estrae l'indice del livello dato. Una foglia nella tabella
radice mappa 1 GB in un colpo solo (gigapagina).

**`kvminit()`** costruisce una tabella con due sole voci:

```c
kernel_pt = kalloc();                        // la pagina 0x87fff000
kernel_pt[0] = PA2PTE(0)          | V R W   | A D;   // 0-1 GB: UART e altri dispositivi
kernel_pt[2] = PA2PTE(0x80000000) | V R W X | A D;   // 2-3 GB: tutta la RAM
kvmuse(kernel_pt);   // csrw satp, (8 << 60) | (kernel_pt >> 12) ; sfence.vma
```

- La RAM è mappata con **mappatura identica**: indirizzo virtuale = indirizzo
  fisico. Per questo l'istruzione che segue `csrw satp` continua a funzionare:
  il `pc` era un indirizzo fisico ed è anche un indirizzo virtuale valido.
  Per lo stesso motivo il kernel può usare i puntatori fisici restituiti da
  `kalloc` così come sono.
- Nessuna delle due voci ha il bit `U`: dal codice utente sono inaccessibili.
- `8 << 60` in `satp` seleziona la modalità Sv39; `sfence.vma` svuota la TLB.
- Dopo `kvminit` il kernel gira sempre con la paginazione attiva.

### 6.6 Passo 4: lo spazio di indirizzamento di un processo

Ogni processo ha la sua tabella radice, creata da `uvmcreate()`:

```c
pt = kalloc();
pt[0] = kernel_pt[0];   // stessi dispositivi
pt[2] = kernel_pt[2];   // stessa RAM
// pt[1], il gigabyte 0x40000000-0x7fffffff, è la memoria del processo
```

Le voci 0 e 2 sono condivise: quando arriva una trap il kernel è già mappato e
non serve cambiare `satp`. Lo scheduler carica la tabella del processo con
`kvmuse(p->pagetable)` prima di `swtch` e torna a `kernel_pt` dopo.

**`kexec()`** riempie la voce 1 a partire dal file ELF:

1. per ogni segmento `PT_LOAD` del file, per ogni pagina: `uvmmap(pt, va, perm)`,
   che chiama `walk(pt, va, 1)` per creare le tabelle intermedie mancanti,
   prende una pagina con `kalloc` e scrive la PTE foglia. I permessi vengono
   dai flag del segmento: codice `R X U`, costanti `R U`, dati `R W U`;
2. copia i byte del file con `copyout_raw` (il codice non è scrivibile, quindi
   serve una copia che ignori `W`). La parte oltre `filesz`, la `.bss` del
   programma, resta a zero perché `kalloc` azzera;
3. mappa 4 pagine di stack sotto `USER_TOP` (`0x7fffc000`-`0x7fffffff`, `R W U`);
4. copia gli argomenti in cima allo stack. Per `job 30`:

```
 0x80000000  USER_TOP
 0x7ffffff0  "job\0"
 0x7fffffe0  "30\0"
 0x7fffffc0  argv[] = { 0x7ffffff0, 0x7fffffe0, 0 }   ◄── sp, a1
                                                          a0 = argc = 2
```

5. solo alla fine, quando nulla può più fallire, sostituisce la tabella vecchia
   e la libera con `uvmfree`. Se qualcosa va storto prima, il processo
   conserva la sua memoria e `exec` restituisce -1.

Così è fatta la tabella di `init` dopo `kexec`:

```
 radice (1 pagina)
 ├── [0] gigapagina dispositivi       (del kernel, senza U)
 ├── [2] gigapagina RAM               (del kernel, senza U)
 └── [1] tabella L1 (1 pagina)
      ├── [0]   tabella L0 (1 pagina)       copre 0x40000000-0x401fffff
      │          ├── [1] codice    0x40001000   R X U
      │          └── [2] costanti  0x40002000   R U
      └── [511] tabella L0 (1 pagina)       copre 0x7fe00000-0x7fffffff
                 └── [508..511] stack  0x7fffc000-0x7fffffff   R W U
```

In tutto 10 pagine: 4 di tabelle, 2 di programma, 4 di stack. Si può
verificare: all'avvio la riga `[boot] kalloc` mostra 32129 pagine, e il
comando `ps` subito dopo mostra `free physical pages: 32107`. La differenza, 22 pagine, è
`kernel_pt` (1) + `init` (10) + `sh` (11: ha anche una pagina di dati).

### 6.7 `fork` e la liberazione della memoria

- `uvmcopy()` (in `kfork`) duplica **tutto** l'albero della voce 1: per ogni
  tabella e ogni pagina ne alloca una nuova, copia i 4 KB e mantiene gli
  stessi flag. Padre e figlio hanno quindi pagine fisiche diverse agli stessi
  indirizzi virtuali. È la copia "eager": il copy-on-write è un esercizio futuro.
- `uvmfree()` percorre l'albero della voce 1 con `freetree` e rende ogni
  pagina a `kfree`, tabelle comprese. Le voci 0 e 2 non si toccano: sono del
  kernel. Viene chiamata in `exec` (tabella vecchia) e in `wait`
  (`freeproc`, quando il padre raccoglie lo zombie).

### 6.8 Come il kernel legge la memoria dell'utente: `copyin` e `copyout`

`write(1, buf, n)` passa al kernel un **indirizzo virtuale dell'utente**.
Il kernel non lo usa mai come puntatore:

```c
static uint64 userpage(pagetable_t pt, uint64 va, int need) {
  if (va < USER_BASE || va >= USER_TOP) return 0;   // solo il gigabyte utente
  pte = walk(pt, va, 0);
  if (!pte || !(*pte & PTE_V) || (*pte & need) != need) return 0;
  return PTE2PA(*pte);                              // indirizzo fisico
}
```

`copyin` chiede `U|R`, `copyout` chiede `U|W`, e poi copiano usando
l'**indirizzo fisico**, che il kernel vede grazie alla mappatura identica della RAM.
I motivi sono due:

- **sicurezza:** se il kernel dereferenziasse `buf` così com'è, un programma
  potrebbe passare un indirizzo del kernel (che è mappato!) e farsi
  scrivere o leggere memoria riservata. `userpage` accetta solo indirizzi
  utente con i permessi giusti;
- **hardware:** con il bit `SUM` di `sstatus` a 0 (GlassOS non lo attiva mai),
  la modalità S non può accedere alle pagine con bit `U`. Un accesso diretto
  causerebbe una page fault nel kernel.

### Come osservarlo

- Le righe `[boot]` `kalloc`, `vm` e `proc`: la free list, la tabella del
  kernel e il valore di `satp`, le 10 pagine di `init`.
- `ps`: le pagine libere. Lancia un job e confronta il numero mentre gira e
  dopo che è finito.
- `make qemu-gdb`: con gdb si possono leggere `satp` e la tabella delle pagine
  di un processo.

### Domande di ripasso

1. Come fa un programma a non poter leggere la memoria del kernel, se il kernel è mappato nella sua tabella?
2. La memoria dell'utente è mappata anche mentre gira il kernel: perché `sys_write` usa `copyin` invece di leggere direttamente `buf`?
3. Dopo `csrw satp` in `kvminit` la paginazione è attiva: perché l'istruzione successiva viene trovata, invece di causare una page fault?
4. All'avvio ci sono 32129 pagine libere, con la shell al prompt 32107. Da dove viene la differenza?

<details>
<summary><b>Soluzioni</b></summary>

1. Le pagine del kernel non hanno il bit **U**. L'hardware genera un'eccezione
   se il codice in modalità utente accede a una pagina senza U, e il kernel
   termina il processo.
2. Per sicurezza: `buf` potrebbe essere un indirizzo del kernel (mappato in
   ogni processo) e il kernel finirebbe per leggere o scrivere memoria
   riservata per conto del programma. `copyin` accetta solo indirizzi del
   gigabyte utente con i bit `U` e `R`. In più, con `sstatus.SUM` = 0, la
   modalità S non può accedere alle pagine con bit `U`.
3. Perché la RAM è mappata con mappatura identica: il `pc` era un indirizzo
   fisico, e lo stesso numero come indirizzo virtuale porta alla stessa
   pagina fisica.
4. 22 pagine: 1 per `kernel_pt`; 10 per `init` (4 di tabelle, codice,
   costanti, 4 di stack); 11 per `sh` (le stesse più una pagina di dati).
   La copia di `init` fatta da `fork` per creare la shell è stata liberata
   da `exec("sh")`.

</details>

---

## 7. Chiamate di sistema, interrupt e UART (cap. 6, 36)

> **In breve.** OSTEP cap. 6 (chiamate di sistema, interrupt) e 36 (dispositivi di I/O).
> File: `include/syscall.h`, `user/usys.S`, `user/user.h`, `kernel/syscall.c`,
> `kernel/uart.c`, `kernel/console.c`.
> Righe `[boot]`: `trap` (numero di chiamate), `timer`, `uart`.

La §4 spiega il **meccanismo** con cui un programma entra nel kernel. Questa
sezione elenca **che cosa** può chiedere (le chiamate di sistema), **quali
eventi** interrompono la CPU (gli interrupt) e come funziona l'unico
dispositivo di GlassOS, la UART.

### 7.1 Le 14 chiamate di sistema

I numeri sono in `include/syscall.h` (condiviso da kernel e programmi), le
funzioni utente in `user/usys.S` (una per chiamata: `li a7, N; ecall; ret`), i
prototipi in `user/user.h`. Lo smistamento è lo `switch` di `syscall()` in
`kernel/syscall.c`.

| N. | Chiamata (lato utente) | Nel kernel | Che cosa fa | OSTEP |
|---|---|---|---|---|
| 1 | `exit(status)` | `kexit` | termina il processo: diventa ZOMBIE e sveglia il padre. Non ritorna | cap. 5 |
| 2 | `fork()` | `kfork` | copia memoria e registri; 0 al figlio, pid del figlio al padre | cap. 5 |
| 3 | `wait(&status)` | `kwait` | aspetta un figlio ZOMBIE, ne copia il codice di uscita e ne libera la memoria | cap. 5 |
| 4 | `exec(nome, argv)` | `sys_exec` → `kexec` | sostituisce la memoria con un programma di `progtab`; copia gli argomenti con `copyinstr` | cap. 5 |
| 5 | `getpid()` | `p->pid` | il pid del processo | cap. 4 |
| 6 | `write(fd, buf, n)` | `sys_write` | solo fd 1 e 2: copia `buf` a blocchi di 128 byte con `copyin` e lo manda alla UART | cap. 6 |
| 7 | `read(fd, buf, n)` | `console_read` | solo fd 0: si blocca finché non c'è una riga intera, poi la copia con `copyout` | cap. 6 |
| 8 | `sleep(n)` | `sys_sleep` | si blocca per `n` tick (stato SLEEPING) | cap. 4 |
| 9 | `uptime()` | `ticks` | i tick trascorsi dall'avvio | |
| 10 | `yield()` | `yield` | cede volontariamente la CPU (evento YIELD) | cap. 6 |
| 11 | `getruntime()` | `p->runtime` | i tick di CPU usati dal processo | cap. 7 |
| 12 | `sysctl(chiave, a, b)` | `sched_ctl` | le "manopole" dello scheduler e della traccia (§5.10) | cap. 7-9 |
| 13 | `ps()` | `procdump` | stampa la tabella dei processi e le pagine libere | |
| 14 | `halt()` | `sbi_shutdown` | spegne la macchina con l'estensione SRST di OpenSBI; QEMU termina | |

Regole comuni:
- il numero va in `a7`, gli argomenti in `a0`-`a5`, il risultato torna in `a0`;
- -1 indica un errore (puntatore non valido, fd non supportato, programma inesistente);
- un numero sconosciuto non manda in crash il kernel: stampa
  `unknown system call` e restituisce -1;
- gli indirizzi passati dal programma non vengono mai usati come puntatori:
  passano sempre da `copyin`, `copyout` o `copyinstr` (§6.8).

Mancano tutte le chiamate legate ai file (`open`, `close`, `dup`, `pipe`,
`link`, `unlink`...), oltre a `kill` e `sbrk`: non c'è ancora un file system né
memoria dinamica. Arriveranno con i blocchi 2 (`sbrk`), 3 (`clone`, lock) e
5 (file).

### 7.2 Come si aggiunge una chiamata di sistema

Quattro file, per esempio per un'ipotetica `int foo(void)`:

1. `include/syscall.h`: `#define SYS_foo 15` e `SYS_COUNT` a 15;
2. `user/usys.S`: `SYSCALL(foo)`, lo stub che mette 15 in `a7` ed esegue `ecall`;
3. `user/user.h`: `int foo(void);`
4. `kernel/syscall.c`: `case SYS_foo: r = ...; break;`, con gli argomenti in
   `tf->a0`...`tf->a5`; se un argomento è un puntatore, si passa da
   `copyin`/`copyout` (§6.8).

Il Makefile ricompila tutto; la riga `[boot] trap` mostrerà 15 chiamate.
Per esercitarsi c'è il [laboratorio](lab-syscall.it.md): `getppid`,
`getprocinfo` con un puntatore, un programma che le usa e la misura del costo
di una chiamata di sistema.

### 7.3 Le sorgenti di interrupt

RISC-V prevede tre tipi di interrupt per la modalità S. GlassOS ne abilita
**uno solo**: in `timerinit()` accende soltanto il bit `STIE` di `sie`.

| Tipo | `scause` | In GlassOS |
|---|---|---|
| **Timer** (STI) | interrupt, codice 5 | **sì**: 100 al secondo (1 tick = 10 ms), richiesti a OpenSBI con `sbi_set_timer` |
| Software (SSI) | interrupt, codice 1 | no: serve a far comunicare le CPU, arriverà con il multicore (blocco 3) |
| Esterni (SEI), dai dispositivi tramite il controller PLIC | interrupt, codice 9 | no: la UART lavora in polling; gli interrupt dei dispositivi sono previsti nel blocco 4 |

Le altre trap sono **eccezioni**, causate dall'istruzione in esecuzione:

| `scause` | Eccezione | Che cosa fa GlassOS |
|---|---|---|
| 8 | `ecall` dalla modalità U | chiamata di sistema (§4.5) |
| 2 | istruzione illegale | termina il processo (§4.9) |
| 12, 13, 15 | page fault in esecuzione, lettura, scrittura | termina il processo (§4.9) |
| qualunque | eccezione dentro il kernel | `panic` |

L'interrupt del timer può arrivare solo in due punti: mentre gira un programma
utente (`uservec` → `usertrap`) o nel ciclo idle dello scheduler
(`kernelvec` → `kerneltrap`). Nel resto del kernel gli interrupt sono spenti
(§4.6). `uptime()` conta i tick dall'avvio, `getruntime()` quelli in cui il
processo era in esecuzione.

### 7.4 La UART: l'unico dispositivo

```
[boot] uart     ch. 36    16550 at 0x10000000, polled, set up by OpenSBI
```

La UART (Universal Asynchronous Receiver-Transmitter) è una porta seriale: è il
canale da cui passa tutto quello che vedi e scrivi.

**Perché la UART.**
- È il dispositivo più semplice: la 16550 della macchina `virt` di QEMU si
  usa con tre registri a indirizzi fissi, e `kernel/uart.c` è una trentina di
  righe. Uno schermo e una tastiera veri richiederebbero un driver per il
  framebuffer, i font, il protocollo della tastiera.
- QEMU con `-nographic` (nel Makefile) collega la UART a stdin e stdout del
  terminale: scrivi nel terminale ed è come digitare su una tastiera collegata
  alla seriale. Per questo `tools/run.sh` può mandare i comandi delle demo in
  pipe e salvarne l'output.
- È già pronta: OpenSBI la usa per il suo banner, quindi velocità e formato
  sono impostati. `uartinit()` non programma niente.
- Anche i sistemi veri hanno una console seriale (in Linux `console=ttyS0`),
  perché funziona prima di qualunque altro driver.

**I registri usati** (`UART0` = `0x10000000`, mappato dalla voce 0 della
tabella del kernel, §6.5):

| Registro | Offset | Uso |
|---|---|---|
| `THR` (Transmit Holding Register) | 0, in scrittura | il byte da trasmettere |
| `RHR` (Receive Holding Register) | 0, in lettura | il byte ricevuto |
| `LSR` (Line Status Register) | 5 | bit 0 = è arrivato un byte; bit 5 = si può trasmettere |

**Polling, non interrupt.** Il driver controlla `LSR` in un ciclo:
`uart_putc` aspetta che il bit 5 sia a 1 e poi scrive `THR` (convertendo
`\n` in `\r\n` per il terminale); `uart_getc` restituisce `RHR` se il bit 0 è
a 1, altrimenti -1. Usare gli interrupt richiederebbe di programmare il PLIC,
un gestore per l'interrupt della UART e un buffer: è il materiale del
capitolo 36 (polling contro interrupt), lasciato al blocco 4.

**Il viaggio di un carattere in uscita** (`printf` in un programma):

```
 U  printf → write(1, buf, n) → ecall
 S  sys_write: copyin a blocchi di 128 byte → uart_putc per ogni byte
    uart_putc: aspetta LSR bit 5 → scrive THR
 QEMU  il byte appare sul terminale
```

Anche il kernel scrive sulla UART con `kprintf`: messaggi `[boot]`, righe
`@` della traccia, `ps`, `panic`.

**Il viaggio di un carattere in ingresso** (`kernel/console.c`):

```
 QEMU   premi un tasto: il byte entra nella coda di ricezione della UART
        (ci resta finché qualcuno non lo legge)
 U      la shell chiama read(0, buf, n)
 S      console_read: nessuna riga pronta → reader_waiting = 1, sleep
 S      a ogni tick, clockintr → console_poll():
          c'è qualcuno in attesa? sì → legge RHR finché ci sono byte:
            eco del carattere sul terminale, gestione del backspace,
            aggiunta al buffer della riga (128 caratteri)
          arrivato '\n' → riga pronta → wakeup
 S      console_read si risveglia → copyout della riga nel buffer della shell
 U      read restituisce il numero di byte
```

Due conseguenze da notare:
- l'eco e la lettura avvengono al tick, quindi con un ritardo di al massimo
  10 ms, che a mano non si nota;
- `console_poll` legge la UART **solo se qualcuno aspetta input**. Mentre un
  job è in esecuzione, i comandi scritti in anticipo restano nella coda della
  UART e la shell li riceve quando torna a chiedere una riga. Così le demo
  possono mandare tutti i comandi insieme.

### Come osservarlo

- Ogni comando della shell usa `fork`, `exec`, `wait`; `ps` e `halt` sono
  chiamate di sistema dirette.
- `make qemu-gdb` con un breakpoint su `syscall`: `p->tf.a7` è il numero
  della chiamata.
- Scrivi un comando mentre gira un job lungo: non compare finché la shell non
  torna a leggere (§7.4).

### Domande di ripasso

1. Che cosa succede se un programma esegue `ecall` con `a7` = 99?
2. Perché `console_poll` legge la UART solo quando qualcuno è in attesa di input?
3. Quali interrupt sono abilitati in GlassOS? Come arriva al kernel un tasto premuto?

<details>
<summary><b>Soluzioni</b></summary>

1. `syscall()` non trova il numero nello `switch`: stampa
   `unknown system call`, mette -1 in `tf->a0` e il programma continua.
   Il kernel non si fida mai dei valori che arrivano dal programma.
2. Così i caratteri scritti mentre gira un job restano nella coda della UART
   e arrivano alla shell nell'ordine giusto quando chiede la riga
   successiva. Se il kernel li leggesse sempre, dovrebbe conservarli in un
   buffer suo e farne l'eco nel mezzo dell'output del job.
3. Solo l'interrupt del timer (bit `STIE` di `sie`). Un tasto non genera
   interrupt: il byte resta nella UART finché `console_poll`, chiamata da
   `clockintr` a ogni tick, non lo legge da `RHR`. È polling, con un ritardo
   massimo di 10 ms.

</details>

---

## Appendice A. Mappa dei file

Le righe sono approssimative. ★ = da leggere per primi. Un ordine di lettura
consigliato: `proc.h` → `user/sh.c` (funzione `runline`) → `trap.c` →
`kernelvec.S` e `swtch.S` → `scheduler()` in `proc.c` → `sched_rr.c` →
`sched_mlfq.c`.

### Avvio e trap (OSTEP cap. 6)

| File | Righe | Ruolo | Funzioni chiave |
|---|---|---|---|
| `kernel/entry.S` | 23 | primo codice eseguito | `_entry` |
| `kernel/main.c` | 39 | sequenza di inizializzazione | `main` |
| ★ `kernel/trap.c` | 122 | gestione di chiamate di sistema, timer ed eccezioni | `usertrap`, `usertrapret`, `kerneltrap`, `clockintr` |
| ★ `kernel/kernelvec.S` | 128 | salvataggio e ripristino dei registri nelle trap | `uservec`, `userret`, `kernelvec` |
| `kernel/syscall.c` | 89 | tabella delle chiamate di sistema | `syscall`, `sys_exec`, `sys_write` |

### Processi e scheduling (OSTEP cap. 4-9)

| File | Righe | Ruolo | Funzioni chiave |
|---|---|---|---|
| ★ `kernel/proc.h` | 61 | `struct proc`, `trapframe`, `context` | |
| ★ `kernel/proc.c` | 292 | ciclo di vita dei processi e ciclo dello scheduler | `scheduler`, `kfork`, `kexit`, `kwait`, `sleep`, `wakeup`, `yield` |
| ★ `kernel/swtch.S` | 35 | il context switch | `swtch` |
| `kernel/exec.c` | 127 | caricatore di programmi ELF | `kexec` |
| `kernel/sched.h` | 43 | interfaccia delle politiche | `struct sched_policy` |
| `kernel/sched.c` | 173 | code, cambio di politica, `sysctl` | `sched_ctl`, `q_push`, `q_pop` |
| `kernel/sched_fifo.c` | 13 | FIFO (cap. 7) | |
| `kernel/sched_sjf.c` | 43 | SJF e STCF (cap. 7) | `pick`, `stcf_tick` |
| `kernel/sched_rr.c` | 22 | round robin (cap. 7) | `tick` |
| ★ `kernel/sched_mlfq.c` | 90 | MLFQ con le 5 regole (cap. 8) | `tick`, `global_tick` |
| `kernel/sched_lottery.c` | 56 | lottery (cap. 9) | `pick` |

### Memoria (OSTEP cap. 17-20)

| File | Righe | Ruolo | Funzioni chiave |
|---|---|---|---|
| `kernel/kalloc.c` | 43 | allocatore di pagine fisiche con free list | `kinit`, `kalloc`, `kfree` |
| `kernel/vm.c` | 205 | tabelle Sv39 e copie tra kernel e utente | `walk`, `uvmcopy`, `uvmfree`, `copyin`, `copyout` |
| `kernel/riscv.h` | 54 | registri di controllo (CSR) e macro delle PTE | |

### Dispositivi e supporto

| File | Ruolo |
|---|---|
| `kernel/uart.c` | driver della seriale 16550, in polling |
| `kernel/console.c` | lettura di una riga dalla tastiera, con eco |
| `kernel/sbi.c` | chiamate a OpenSBI: timer e spegnimento |
| `kernel/printf.c` | `kprintf`, `panic` e `trace` (le righe `@ ...`) |
| `kernel/param.h` | costanti: numero di processi, indirizzi, frequenza del timer |
| `kernel/defs.h` | prototipi di tutte le funzioni del kernel |

### Spazio utente

| File | Ruolo |
|---|---|
| `user/start.S` | `_start`: chiama `main(argc, argv)` e poi `exit` |
| `user/usys.S` | una funzione per chiamata di sistema: `li a7, N; ecall; ret` |
| `user/ulib.c` | mini libreria C: stringhe, `printf`, `burn` |
| ★ `user/sh.c` | la shell: `fork`, `exec`, `wait`, comandi interni |
| `user/init.c` | primo processo: avvia la shell e adotta gli orfani |
| `user/job.c`, `iojob.c`, `cpu.c`, `forkdemo.c` | carichi di lavoro per le demo |
| `user/systest.c`, `include/procinfo.h` | il [laboratorio sulle chiamate di sistema](lab-syscall.it.md): il verificatore e la struttura di `getprocinfo` |

---

## Appendice B. Strutture dati del kernel

Tutte le strutture del blocco 1, con la sezione che le spiega e il punto della
memoria dove vivono.

| Struttura | File | Contenuto | Dove vive | Sezione |
|---|---|---|---|---|
| `struct proc` | `proc.h` | stato, pid, nome, padre, `chan`, `pagetable`, `trapframe`, `context`, statistiche, campi delle politiche | `procs[32]` nella `.bss` | §3.2 |
| `struct trapframe` | `proc.h` | 31 registri utente, `epc`, `kernel_sp` | dentro `struct proc` | §4.5 |
| `struct context` | `proc.h` | `ra`, `sp`, `s0`-`s11` | dentro `struct proc` e `struct cpu` | §4.7 |
| `struct cpu` | `proc.h` | processo in esecuzione, `context` dello scheduler | `cpu0` nella `.bss` | §4.7 |
| `enum procstate` | `proc.h` | `UNUSED` ... `ZOMBIE` | | §3.3 |
| stack del kernel | `proc.c` | 8 KB per processo | `kstacks[32]` nella `.bss` | §3.2 |
| `struct sched_policy` | `sched.h` | nome e 5 funzioni del plugin | 6 istanze, una per file `sched_*.c` | §5.2 |
| `struct pqueue` | `sched.h` | coda intrusiva (`head`, `tail`, `n`) via `p->qnext` | una per politica, `mq[8]` per MLFQ | §5.3 |
| `struct schedparams` | `sched.h` | `quantum`, `allot`, `boost`, `levels`, `seed`, `stay` | `sp`, globale | §5.10 |
| `enum enq_reason` | `sched.h` | `ARRIVE`, `WAKE`, `PREEMPT`, `YIELD`, `REQUEUE` | | §5.2 |
| `struct run` | `kalloc.c` | `next` della free list | dentro le pagine libere | §6.4 |
| `pagetable_t`, `pte_t` | `types.h` | tabella Sv39: 512 voci da 64 bit | pagine di `kalloc` | §6.5 |
| `kernel_pt` | `vm.c` | la tabella del kernel | la prima pagina di `kalloc` | §6.5 |
| `struct progent`, `progtab` | `exec.c` | nome, inizio e fine di ogni programma | `.rodata`, generata dal Makefile | §1.3 |
| `Elf64_Ehdr`, `Elf64_Phdr` | `elf.h` | intestazioni del file ELF | lette nell'immagine in `.rodata` | §3.4 |
| buffer della console | `console.c` | `line[128]`, `len`, `ready`, `reader_waiting` | `.bss` | §7.4 |
| `ticks` | `trap.c` | il tempo del sistema, in tick da 10 ms | `.bss` | §4.6 |
| cancello | `proc.c`, `sched.c` | `gate_closed`, `release_pending`, `batch_t0` | `.bss` | §5.4 |

**Che cosa non c'è ancora:** lock (blocco 3: oggi una sola CPU e un kernel non
interrompibile li rendono superflui), tabella dei file aperti, inode e buffer
cache (blocco 5), un allocatore per oggetti piccoli (blocco 2), una
descrizione delle regioni di memoria di un processo (blocco 2).

---

## Appendice C. Glossario

| Termine | Significato |
|---|---|
| **allotment** | in MLFQ, il tempo che un job può usare a un livello prima di scendere (§5.8) |
| **`.bss`** | sezione del kernel con le variabili globali non inizializzate; `_entry` la azzera (§2.3) |
| **boost** | in MLFQ, il ritorno periodico di tutti i job al livello 0 (§5.8) |
| **canale** (`chan`) | l'indirizzo su cui un processo dorme in `sleep`; `wakeup` sveglia chi dorme su quel canale (§3.6) |
| **cancello** | meccanismo della shell per far arrivare più job nello stesso tick (§5.4) |
| **context** | i 14 registri del kernel salvati da `swtch` (§4.7) |
| **CSR** | Control and Status Register: registri speciali come `stvec`, `sepc`, `satp` (§4.3) |
| **device tree** | descrizione dell'hardware che OpenSBI passa in `a1`; GlassOS non la legge |
| **`ecall`** | istruzione che provoca una trap verso il livello superiore: chiamata di sistema dal programma, chiamata a OpenSBI dal kernel |
| **gigapagina** | voce della tabella radice Sv39 che mappa 1 GB in un colpo solo (§6.5) |
| **HELD** | stato di un processo trattenuto dal cancello (§5.4) |
| **identity mapping** | mappatura con indirizzo virtuale = indirizzo fisico (§6.5) |
| **M, S, U-mode** | modalità Machine (firmware), Supervisor (kernel), User (programmi) (§1.1) |
| **OpenSBI** | il firmware in M-mode: avvia la macchina e offre al kernel timer e spegnimento (§2.1) |
| **oracolo** | la durata dei job che la shell dichiara a SJF e STCF (§5.6) |
| **PMP** | Physical Memory Protection: con essa OpenSBI rende la propria memoria inaccessibile al kernel (§6.2) |
| **PTE** | Page Table Entry: voce della tabella delle pagine, con indirizzo fisico e bit `V R W X U A D` (§6.5) |
| **quanto** | il tempo massimo di CPU in un turno, in tick (RR, MLFQ, lottery) |
| **`satp`** | CSR che indica la tabella delle pagine in uso e la modalità Sv39 (§6.5) |
| **SBI** | Supervisor Binary Interface: l'interfaccia tra kernel e OpenSBI |
| **`sret`** | istruzione di ritorno da una trap: torna alla modalità salvata in `SPP` (§4.4) |
| **Sv39** | lo schema di paginazione RISC-V a 3 livelli e indirizzi virtuali di 39 bit (§6.5) |
| **tick** | intervallo tra due interrupt del timer: 10 ms |
| **trap** | passaggio al kernel causato da chiamata di sistema, interrupt o eccezione (§4) |
| **trapframe** | i registri utente salvati da `uservec` a ogni trap (§4.5) |
| **UART** | la porta seriale da cui passano input e output (§7.4) |
| **zombie** | processo terminato il cui padre non ha ancora chiamato `wait` (§3.3) |
