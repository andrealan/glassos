*[English](internals-block1.md) | Italiano*

# GlassOS, blocco 1: dispensa sugli internals

Questa dispensa descrive come è fatto dentro il blocco 1 di GlassOS:
- come si costruisce l'immagine del kernel;
- come avviene l'avvio, passo per passo;
- quali sono i file principali e le strutture dati;
- come funzionano i percorsi fondamentali: chiamata di sistema, timer, context switch, `fork`/`exec`/`wait`.

Riferimenti: OSTEP capitoli 4-9 (processi, API dei processi, limited direct
execution, scheduling, MLFQ, lottery) e 18-20 (paginazione), lezioni 1-3 del corso.
Per l'uso del sistema e le demo vedi il [README](../README.it.md).

---

## 1. Il quadro generale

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

### Le cartelle

```
glassos/
├── kernel/     il kernel (circa 1950 righe di C e assembly)
├── user/       programmi utente e una piccola libreria C
├── include/    syscall.h: numeri delle chiamate di sistema, condiviso
├── lib/        format.c: il printf usato sia dal kernel sia dai programmi
├── tools/      gantt.py (traccia → Gantt) e run.sh (esegue le demo)
├── demos/      script delle demo
└── Makefile
```

---

## 2. Come si costruisce l'immagine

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

## 3. L'avvio, passo per passo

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
 ┌─ kernel/main.c: main() ──────────────────────────────────────────────────┐
 │  kprintf    "GlassOS - a glass-box operating system for OSTEP"           │
 │  kinit()       kalloc.c  tutta la RAM libera in una free list di pagine  │
 │  kvminit()     vm.c      tabella delle pagine del kernel; attiva Sv39    │
 │  procinit()    proc.c    tabella dei processi: tutti UNUSED              │
 │  sched_init()  sched.c   politica iniziale: round robin, quanto 1        │
 │  trapinit()    trap.c    stvec = kernelvec (dove saltare per le trap)    │
 │  timerinit()   trap.c    primo interrupt del timer tra 10 ms; abilita    │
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

Il primo processo non nasce con `fork`: `userinit()` lo costruisce a mano.
Al suo primo turno parte da `forkret()`, lo stesso punto di ogni figlio appena
creato, che lo "fa tornare" in modalità utente come se fosse appena uscito da una trap.

### La memoria dopo l'avvio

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

Ogni processo ha una tabella Sv39 a 3 livelli. Le voci della tabella radice sono usate così:
- **0**: dispositivi, una gigapagina del kernel;
- **1**: memoria del processo, pagine da 4 KB;
- **2**: tutta la RAM con mappatura identica, una gigapagina del kernel.

Le voci 0 e 2 sono uguali in tutti i processi, quindi entrando nel kernel non serve cambiare tabella.

---

## 4. I file principali

Le righe indicano la dimensione approssimativa. ★ = da leggere per primi.

### Avvio e trap (OSTEP cap. 6)

| File | Righe | Ruolo | Funzioni chiave |
|---|---|---|---|
| `kernel/entry.S` | 23 | primo codice eseguito | `_entry` |
| `kernel/main.c` | 16 | sequenza di inizializzazione | `main` |
| ★ `kernel/trap.c` | 116 | gestione di chiamate di sistema, timer ed eccezioni | `usertrap`, `usertrapret`, `kerneltrap`, `clockintr` |
| ★ `kernel/kernelvec.S` | 128 | salvataggio e ripristino dei registri nelle trap | `uservec`, `userret`, `kernelvec` |
| `kernel/syscall.c` | 89 | tabella delle chiamate di sistema | `syscall`, `sys_exec`, `sys_write` |

### Processi e scheduling (OSTEP cap. 4-9)

| File | Righe | Ruolo | Funzioni chiave |
|---|---|---|---|
| ★ `kernel/proc.h` | 61 | `struct proc`, `trapframe`, `context` | |
| ★ `kernel/proc.c` | 287 | ciclo di vita dei processi e ciclo dello scheduler | `scheduler`, `kfork`, `kexit`, `kwait`, `sleep`, `wakeup`, `yield` |
| ★ `kernel/swtch.S` | 35 | il context switch | `swtch` |
| `kernel/exec.c` | 114 | caricatore di programmi ELF | `kexec` |
| `kernel/sched.h` | 43 | interfaccia delle politiche | `struct sched_policy` |
| `kernel/sched.c` | 162 | code, cambio di politica, `sysctl` | `sched_ctl`, `q_push`, `q_pop` |
| `kernel/sched_fifo.c` | 13 | FIFO (cap. 7) | |
| `kernel/sched_sjf.c` | 43 | SJF e STCF (cap. 7) | `pick`, `stcf_tick` |
| `kernel/sched_rr.c` | 22 | round robin (cap. 7) | `tick` |
| ★ `kernel/sched_mlfq.c` | 90 | MLFQ con le 5 regole (cap. 8) | `tick`, `global_tick` |
| `kernel/sched_lottery.c` | 56 | lottery (cap. 9) | `pick` |

### Memoria (OSTEP cap. 17-20)

| File | Righe | Ruolo | Funzioni chiave |
|---|---|---|---|
| `kernel/kalloc.c` | 41 | allocatore di pagine fisiche con free list | `kinit`, `kalloc`, `kfree` |
| `kernel/vm.c` | 203 | tabelle Sv39 e copie tra kernel e utente | `walk`, `uvmcopy`, `uvmfree`, `copyin`, `copyout` |
| `kernel/riscv.h` | 53 | registri di controllo (CSR) e macro delle PTE | |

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

---

## 5. Le strutture dati

### `struct proc` (`kernel/proc.h`)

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

Tutti i processi stanno in un array fisso, `procs[32]`. Ogni processo ha anche
uno stack del kernel da 8 KB.

### Due insiemi di registri salvati

| | `trapframe` | `context` |
|---|---|---|
| Quando si salva | il programma entra nel kernel (trap) | il kernel cede la CPU (`swtch`) |
| Chi lo salva | `uservec` in `kernelvec.S` | `swtch` in `swtch.S` |
| Quanti registri | tutti i 31 + `epc` (dove riprendere) | 14 (`ra`, `sp`, `s0`-`s11`) |
| A cosa serve | tornare al programma utente | tornare dentro il kernel, dove si era fermato |

### Gli stati di un processo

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
`job 30 & job 5` vengono rilasciati tutti insieme all'inizio del tick successivo.

### `struct sched_policy` (`kernel/sched.h`)

```c
struct sched_policy {
  const char *name;
  void (*init)(void);                        // svuota le code
  void (*enqueue)(struct proc *p, int why);  // p diventa pronto
  struct proc *(*pick)(void);                // sceglie il prossimo
  int (*tick)(struct proc *cur);             // a ogni tick: 1 = togli la CPU
  void (*global_tick)(void);                 // opzionale (boost MLFQ)
};
```

Il ciclo dello scheduler conosce solo queste cinque funzioni: ogni politica è
un "plugin" in un suo file.

---

## 6. I percorsi fondamentali

### 6.1 Chiamata di sistema: `write(1, "ciao", 4)`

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

### 6.2 Interrupt del timer (ogni 10 ms)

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

### 6.3 Context switch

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

`swtch` salva 14 registri nel `context` del vecchio, carica quelli del nuovo
e fa `ret`. Siccome `ra` e `sp` sono cambiati, quel `ret` continua nel codice
dell'altro processo.

### 6.4 `fork`, `exec`, `exit`, `wait`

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

### 6.5 Come si osserva tutto: la traccia

Con `trace on`, il kernel chiama `trace()` in ogni punto di decisione e stampa
righe come `@ t=48 cpu=0 RUN pid=4 level=0`. `tools/gantt.py` le legge, ricostruisce
per ogni job gli intervalli in cui era in esecuzione, pronto o bloccato, e
calcola tempo di risposta, turnaround e attesa (cap. 7).

| Evento | Dove nasce | Significato |
|---|---|---|
| `ARRIVE` | `make_runnable` | un processo entra per la prima volta in coda |
| `RUN` | `scheduler` | un processo riceve la CPU |
| `PREEMPT` / `YIELD` | `yield` | perde la CPU / la cede |
| `BLOCK` / `WAKE` | `sleep` / `make_runnable` | si blocca / torna pronto |
| `EXEC`, `SPAWN`, `EXIT` | `kexec`, `kfork`, `kexit` | ciclo di vita |
| `PRIO`, `BOOST`, `LOTTERY` | politiche MLFQ e lottery | decisioni della politica |

---

## 7. Domande di ripasso

1. Perché il kernel viene collegato all'indirizzo `0x80200000` e non a `0x80000000`?
2. Che cosa succederebbe se `_entry` non azzerasse la `.bss`?
3. Qual è la differenza tra `trapframe` e `context`? Chi salva ciascuno?
4. Perché `usertrap` aggiunge 4 a `epc` per le chiamate di sistema ma non per il timer?
5. Il primo processo non è creato da `fork`: come arriva in modalità utente?
6. Perché la memoria di un processo terminato si libera in `wait` e non in `exit`?
7. Come fa un programma a non poter leggere la memoria del kernel, se il kernel è mappato nella sua tabella?
8. In quale funzione una politica decide di togliere la CPU a un processo? E chi la chiama?
9. Perché nel blocco 1 non servono lock?

<details>
<summary><b>Soluzioni</b></summary>

1. Perché da `0x80000000` a circa `0x80060000` c'è OpenSBI, che protegge la
   propria memoria. Per convenzione OpenSBI salta a `0x80200000` (lo si vede
   nella riga "Domain0 Next Address" all'avvio).
2. Le variabili globali partirebbero con valori casuali: per esempio la free
   list di `kalloc` o gli stati dei processi in `procs[]`. Il C garantisce che
   le globali partano da zero, e qui non c'è un sistema operativo sotto che lo faccia.
3. Il `trapframe` contiene tutti i registri del programma utente e lo salva
   `uservec` quando il programma entra nel kernel. Il `context` contiene solo
   i 14 registri callee-saved del kernel e lo salva `swtch` quando il kernel
   cede la CPU a un altro processo.
4. Dopo una chiamata di sistema il programma deve riprendere dall'istruzione
   **successiva** a `ecall` (ogni istruzione è lunga 4 byte). Con il timer il
   programma è stato interrotto a metà del lavoro e deve rieseguire proprio
   l'istruzione che non aveva ancora eseguito.
5. `userinit()` crea la `struct proc` e carica `init` con `kexec()`. Il suo
   `context` ha `ra = forkret`, quindi al primo `swtch` lo scheduler
   "ritorna" in `forkret()`, che chiama `usertrapret()`: questo esegue `sret`
   verso l'indirizzo di partenza del programma.
6. Durante `exit` il processo è ancora in esecuzione e usa la propria tabella
   delle pagine (è quella scritta in `satp`) e il proprio stack del kernel.
   Non può liberarli mentre li sta usando: lo fa il padre in `wait`.
7. Le pagine del kernel non hanno il bit **U**. L'hardware genera un'eccezione
   se il codice in modalità utente accede a una pagina senza U, e il kernel
   termina il processo.
8. Nella funzione `tick` della politica (per esempio `tick` in
   `sched_rr.c`). La chiama `usertrap` in `trap.c` a ogni interrupt del timer;
   se restituisce 1, `usertrap` chiama `yield()`.
9. C'è una sola CPU, e il kernel gira con gli interrupt spenti, tranne nel
   ciclo idle dello scheduler, dove non tocca strutture condivise. Quindi due
   esecuzioni del codice del kernel non possono mai sovrapporsi. Nel blocco 3,
   con più CPU, questa garanzia sparisce.

</details>
