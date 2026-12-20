# GlassOS

*[English](README.md) | Italiano*

Un sistema operativo giocattolo "di vetro", per mostrare dal vivo i concetti di
[OSTEP](https://pages.cs.wisc.edu/~remzi/OSTEP/). Gira su RISC-V a 64 bit
dentro QEMU, è scritto in C (circa 2000 righe di kernel) e ogni evento
importante esce sulla seriale come riga di traccia. Uno script Python
trasforma la traccia in un diagramma di Gantt e nelle metriche del libro,
e stampa il comando del simulatore OSTEP che modella lo stesso esperimento.

Questo è il **blocco 1** (lezioni 1-3): processi, `fork/exec/wait`, trap,
timer, context switch e cinque politiche di scheduling intercambiabili a caldo.

> **Nota sulla lingua:** messaggi della shell, script delle demo, commenti del
> codice e output del Gantt sono in inglese. Questa pagina spiega il sistema in italiano.

- [Requisiti](#requisiti)
- [Uso](#uso)
- [Confronto con i simulatori di OSTEP](#confronto-con-i-simulatori-di-ostep)
- [Come funziona il blocco 1](#come-funziona-il-blocco-1)
- [Mappa dei file](#mappa-dei-file)
- [Capitoli di OSTEP e componenti di GlassOS](#capitoli-di-ostep-e-componenti-di-glassos)
- [Dispensa sugli internals](docs/internals-block1.it.md): avvio, inizializzazione della memoria, limited direct execution, chiamate di sistema, interrupt e UART, file principali, strutture dati, domande di ripasso
- [Prossimi blocchi](#prossimi-blocchi)

## Requisiti

Ubuntu/Debian, oppure Windows con WSL Ubuntu:

```bash
sudo apt install gcc-riscv64-unknown-elf qemu-system-misc python3 make
```

macOS (Homebrew): il compilatore si chiama `riscv64-elf-gcc`. Il Makefile
riconosce da solo quale nome è installato, quindi gli stessi comandi funzionano
su Linux e su macOS (per forzare un prefisso: ad esempio `make TOOLPREFIX=riscv64-elf- qemu`).

```bash
brew install riscv64-elf-gcc qemu
```

Se Homebrew si ferma con *"Your Command Line Tools (CLT) does not support macOS"*,
bisogna aggiornare gli strumenti da sviluppatore di Apple
(Impostazioni di Sistema → Generali → Aggiornamento software, oppure
`sudo xcode-select --install`) e poi ripetere `brew install`.

## Uso

```bash
make qemu
```

Avvia la shell. Si esce con `halt`, oppure con Ctrl-A e poi x.

```text
glass$ help
glass$ sched mlfq levels=3 q=2 allot=2 boost=20
glass$ trace on
glass$ job 30 & iojob 1 3 10
glass$ ps
```

Non c'è ancora un file system (arriva nel blocco 5), quindi comandi come `ls`
non esistono: i programmi disponibili sono quelli elencati da `help`.

### Le demo

Le demo pronte stanno in `demos/` ed eseguono una sequenza di comandi:

```bash
make demo D=demos/fifo-sjf.txt
```

Ogni demo stampa il Gantt nel terminale e crea `out/<demo>.log` (l'output
completo) e `out/<demo>.html` (il Gantt grafico, da proiettare in aula).

| Demo | Lezione | Cosa mostra |
|---|---|---|
| `block1-tour.txt` | 1-3 | **Tutto il blocco in un'unica esecuzione**: processi, fork, FIFO, SJF, RR, MLFQ, lottery. La guida per presentarla è in [`docs/demo-block1.it.md`](docs/demo-block1.it.md) |
| `virtualization.txt` | 1-2 | `cpu A & cpu B & cpu C` (OSTEP cap. 2), `forkdemo` (cap. 5), `ps` |
| `fifo-sjf.txt` | 3 | Il convoy effect di FIFO e come lo risolve SJF (cap. 7) |
| `rr.txt` | 3 | Tempo di risposta contro turnaround: SJF, RR con quanto 1 e 5 (cap. 7) |
| `mlfq.txt` | 3 | Retrocessione, starvation, boost, job che inganna lo scheduler (cap. 8, fig. 8.3-8.6) |
| `lottery.txt` | 3 | Biglietti, unfairness e job lunghi contro job corti (cap. 9, fig. 9.2) |

Per scrivere una demo nuova basta un file di testo con i comandi della shell.
Le righe che iniziano con `#` sono commenti e compaiono nel log.

### I comandi della shell

| Comando | Effetto |
|---|---|
| `sched` | mostra la politica corrente |
| `sched fifo\|sjf\|stcf\|rr\|mlfq\|lottery [q=N] [allot=N] [boost=N] [levels=N] [stay=0\|1] [seed=N]` | cambia politica a caldo |
| `trace on\|off` | accende o spegne la traccia |
| `ps` | tabella dei processi e memoria libera |
| `A & B & C` | lancia più programmi che arrivano **nello stesso tick** |
| `t=N prog` | dà N biglietti della lotteria a `prog` |
| `echo`, `help`, `halt` | |

Programmi utente:

| Programma | Cosa fa |
|---|---|
| `job N` | usa N tick di CPU e termina: è il "job" dei simulatori |
| `iojob C I R` | R volte: C tick di CPU, poi I tick di I/O |
| `cpu STR [N]` | `cpu.c` del capitolo 2: stampa STR ogni secondo |
| `forkdemo` | `p2.c` del capitolo 5: fork e wait |

1 tick = 10 ms. Tutte le durate sono in tick, come le unità di tempo dei simulatori.

### Debug

```bash
make qemu-gdb
```

In un altro terminale:

```bash
gdb-multiarch build/kernel.elf -ex 'target remote :1234'
```

`build/kernel.asm` contiene il disassemblato del kernel con il sorgente C.

## Confronto con i simulatori di OSTEP

Gli esperimenti delle demo sono stati confrontati con
[ostep-homework](https://github.com/remzi-arpacidusseau/ostep-homework):

| Esperimento | GlassOS | Simulatore |
|---|---|---|
| FIFO, job 30,5,5 | risposta 21,67, turnaround 35,00 | `scheduler.py`: identico |
| SJF, job 30,5,5 | risposta 5,00, turnaround 18,33 | identico |
| SJF, job 20,20,20 | turnaround 40,00 | identico |
| RR q=1, job 20,20,20 | risposta 1,00, turnaround 59,00 | identico |
| RR q=5, job 20,20,20 | risposta 5,00, turnaround 55,00 | identico |
| MLFQ, esperimenti 1-4 di `mlfq.txt` | | `mlfq.py`: identico |
| MLFQ con `stay=0` e I/O (esperimento 5) | turnaround 51 e 70 | `mlfq.py`: 48 e 71 |

Con `stay=0` e I/O le differenze di qualche tick vengono dall'ordine in cui
`mlfq.py` gestisce la fine dell'I/O rispetto al quanto: una buona domanda da fare agli studenti.
Per la lotteria il generatore casuale è diverso, quindi si confronta
l'andamento (l'unfairness che cresce verso 1 con job lunghi), non i singoli tick.

## Come funziona il blocco 1

Il blocco 1 copre la prima parte di OSTEP, la **virtualizzazione della CPU**
(capitoli 4-9). La spiegazione segue quattro domande: chi esegue cosa, come
vive un processo, cosa succede a ogni tick e come si osserva tutto.

### 1. I tre livelli di privilegio

```
┌─────────────────────────────────────────┐
│ U-mode   init, sh, job, cpu ...         │  programmi utente
├─────────────────────────────────────────┤
│ S-mode   kernel GlassOS                 │  il "nostro" sistema operativo
├─────────────────────────────────────────┤
│ M-mode   OpenSBI (il firmware)          │  fa da BIOS: timer, spegnimento
├─────────────────────────────────────────┤
│ QEMU     una macchina RISC-V emulata    │  CPU, RAM 128 MB, UART
└─────────────────────────────────────────┘
```

Il processore RISC-V ha tre modalità: Machine, Supervisor e User. Sono il
"modo utente" e il "modo kernel" del capitolo 6, più un livello firmware sotto.
Un programma in U-mode non può toccare l'hardware: per qualsiasi cosa deve
chiedere al kernel.

**Avvio** (`kernel/entry.S`, `kernel/main.c`):

1. OpenSBI salta a `0x80200000`, dove c'è `_entry`. Le righe "Domain0",
   "Boot HART"… che si vedono all'accensione sono OpenSBI che si presenta.
2. `_entry` azzera la memoria non inizializzata, prepara uno stack e chiama `main()`.
3. `main()`:
   - mette tutta la RAM libera in una lista di pagine (`kalloc.c`);
   - accende la paginazione (`vm.c`);
   - programma il timer a 100 Hz, cioè un interrupt ogni 10 ms;
   - crea il primo processo, `init`.

   Ogni passo stampa una riga `[boot]` con il componente, il capitolo di OSTEP
   e i valori reali (indirizzi, pagine libere, frequenza del timer...): vedi
   [Che cosa si vede all'avvio](docs/internals-block1.it.md#che-cosa-si-vede-allavvio).
4. Da lì entra nel ciclo dello scheduler e non ne esce più.
5. `init` crea la shell `sh`. Tutto il resto lo lanci tu.

### 2. Il processo (capitoli 4-5)

Un processo è una `struct proc` (`kernel/proc.h`). Contiene:

- **pid**, nome, genitore;
- **stato**;
- **pagetable**: la sua memoria privata;
- **trapframe**: i registri del programma, salvati quando entra nel kernel;
- **context**: i registri del kernel, salvati quando cede la CPU;
- **statistiche**: arrivo, prima esecuzione, fine, CPU usata. Servono per le metriche del capitolo 7;
- **campi per le politiche**: livello MLFQ, biglietti, durata dichiarata.

Gli stati sono quelli della figura 4.2 del libro, con due aggiunte:

```
           fork()                     lo scheduler lo sceglie
 [HELD] ─────────────► [RUNNABLE] ───────────────────────► [RUNNING]
                          ▲   ▲   ◄─────────────────────────   │  │
                          │   │     tick: la politica           │  │
                          │   │     gli toglie la CPU           │  │
                          │   └──── wakeup ◄── [SLEEPING] ◄─────┘  │  sleep / wait / lettura
                          │                                        │
                                                   exit()  ──► [ZOMBIE] ──► wait() del padre lo libera
```

- **HELD** è il "cancello" della shell. Con `job 30 & job 5 & job 5` la shell
  crea i tre processi tenendoli fermi, poi li libera tutti insieme, all'inizio del
  tick successivo. Così arrivano allo stesso tick, come nei simulatori, dove tutti
  i job partono a t=0. Senza il cancello, il timer potrebbe far partire il primo
  job prima che il secondo esista; liberandoli a metà di un tick, al primo job
  verrebbe addebitato un tick intero di CPU per una sua frazione.
- **ZOMBIE**: il processo è finito, ma il padre non ha ancora raccolto il suo
  codice di uscita con `wait()`.

**Le quattro chiamate del capitolo 5** (`proc.c`, `exec.c`):

- `fork()` copia pagina per pagina la memoria del padre e i suoi registri. Al
  figlio restituisce 0, al padre il pid del figlio.
- `exec()` butta via la memoria e carica un nuovo programma (un file ELF), con
  gli argomenti sullo stack. Non c'è ancora un file system: i programmi utente
  sono incorporati nell'immagine del kernel (vedi `build/userprogs.S`).
- `exit()` rende il processo zombie e sveglia il padre.
- `wait()` aspetta un figlio zombie e ne libera la memoria.

Con questi quattro ingredienti la shell (`user/sh.c`, funzione `runline`)
funziona come la shell Unix descritta nel capitolo 5.

### 3. Limited direct execution (capitolo 6)

È il cuore del blocco. Il programma utente gira **direttamente** sulla CPU,
alla massima velocità. Il kernel riprende il controllo solo in due casi.

**Caso A: il programma chiede qualcosa (chiamata di sistema).** Per esempio `write(1, "ciao", 4)`:

```
 user:   li a7, SYS_write ; ecall            (user/usys.S)
            │  il processore passa in S-mode e salta a uservec
 kernel: uservec      salva i 31 registri nel trapframe     (kernelvec.S)
         usertrap     capisce il motivo: è una ecall          (trap.c)
         syscall      legge a7 e chiama sys_write            (syscall.c)
         usertrapret  prepara il ritorno
         userret      ricarica i registri ; sret             (kernelvec.S)
            │  il processore torna in U-mode, all'istruzione dopo ecall
 user:   continua, con il risultato in a0
```

**Caso B: il programma non vuole cedere la CPU (interrupt del timer).** Un
`job` fa solo calcoli e non chiamerebbe mai il kernel. Ogni 10 ms il timer lo
interrompe con lo stesso percorso, ma con un motivo diverso:

```
usertrap → clockintr()       ticks++, sveglia chi dorme, eventuale boost MLFQ
         → p->runtime++       contabilità della CPU
         → policy->tick(p)    LA POLITICA DECIDE: togliere la CPU? (1 = sì)
         → yield()            se sì: rimetti p in coda e torna allo scheduler
```

È il "cooperativo contro non cooperativo" del libro. Senza il timer,
`job 1000` terrebbe la CPU per sempre.

**Il context switch** (`kernel/swtch.S`, `scheduler()` in `kernel/proc.c`):

```c
for (;;) {
    p = policy->pick();               // chi tocca?
    if (!p) { wfi(); continue; }      // nessuno: dormi fino al prossimo interrupt
    p->state = RUNNING;
    kvmuse(p->pagetable);             // passa alla memoria di p
    swtch(&cpu.ctx, &p->ctx);         // salva i registri dello scheduler, carica quelli di p
    // ...qui si torna quando p cede la CPU
}
```

`swtch` sono 29 istruzioni assembly: salva 14 registri, ne carica altri 14 e
fa `ret`. Quel `ret` "ritorna" nel codice di un altro processo: è tutta qui la
magia della figura 6.3.

**Una CPU, kernel non interrompibile.** Il kernel gira con gli interrupt
spenti, tranne nel ciclo idle dello scheduler, quindi non servono lock. È
voluto: nel blocco 3 si accendono più CPU e si vede cosa si rompe.

### 4. Le politiche sono plugin (capitoli 7-9)

Il ciclo dello scheduler non sa niente di FIFO o MLFQ: chiede tutto a una
`struct sched_policy` (`kernel/sched.h`):

```c
struct sched_policy {
  const char *name;
  void (*init)(void);                          // svuota le code
  void (*enqueue)(struct proc *p, int why);    // p diventa pronto
  struct proc *(*pick)(void);                  // sceglie il prossimo
  int (*tick)(struct proc *cur);               // a ogni tick: 1 = togli la CPU a cur
  void (*global_tick)(void);                   // opzionale (es. boost MLFQ)
};
```

Ogni politica sta in un suo file breve:

| File | Righe | L'idea in una frase |
|---|---|---|
| `sched_fifo.c` | 13 | una coda; `tick` restituisce sempre 0, quindi nessuno viene mai interrotto |
| `sched_sjf.c` | 43 | `pick` sceglie il job più corto; STCF in più controlla a ogni tick se in coda c'è un job più corto |
| `sched_rr.c` | 22 | `tick` conta il quanto; quando finisce, il job torna in fondo alla coda |
| `sched_mlfq.c` | 90 | le 5 regole del capitolo 8, una per blocco di codice, con commenti |
| `sched_lottery.c` | 56 | somma i biglietti, estrae un numero, cammina nella coda fino al vincitore |

`sched mlfq q=2 ...` cambia politica **mentre il sistema gira**: le code
vengono ricostruite con i processi pronti.

Due scelte da conoscere:

- **L'oracolo.** SJF ha bisogno di sapere quanto durano i job, ma un vero
  sistema operativo non può saperlo (lo dice il libro nel capitolo 7). Qui
  glielo dice la shell, leggendo `30` da `job 30`.
- **I burst dichiarati.** `job 30` dice al kernel "sto per usare 30 tick"
  (`sysctl(SC_BURST)`). Se il job finisce proprio su un tick, il kernel non gli
  toglie la CPU un istante prima che chiami `exit`. Senza questa accortezza RR
  con quanto 1 darebbe turnaround medio 60 invece di 59.

**Esercizio:** aggiungere lo stride scheduling (capitolo 9.6) come sesta
politica. Servono un file `kernel/sched_stride.c`, una voce in `policies[]` in
`kernel/sched.c` e una in `polnames[]` in `user/sh.c` (più la costante
`SP_STRIDE` in `include/syscall.h`).

### 5. Come si osserva tutto

Con `trace on`, ogni decisione del kernel stampa una riga. Questo è un estratto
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
@ t=8 cpu=0 EXEC pid=5 name=job args=5
@ t=13 cpu=0 EXIT pid=5 status=0 runtime=5
@ t=13 cpu=0 RUN pid=3 level=0               infine il job da 30
@ t=13 cpu=0 EXEC pid=3 name=job args=30
```

Eventi possibili: `POLICY`, `BATCH`, `SPAWN`, `ARRIVE`, `EXEC`, `RUN`,
`PREEMPT`, `YIELD`, `BLOCK`, `WAKE`, `EXIT`, `PRIO`, `BOOST`, `LOTTERY`.
Il campo `cpu` è già pronto per il blocco 3, quando le CPU saranno più di una.

`tools/gantt.py` legge queste righe e ricostruisce per ogni job gli intervalli
in cui era in esecuzione, pronto o bloccato. Da lì disegna il Gantt e calcola
risposta, turnaround e attesa con le formule del capitolo 7. Ogni numero del
diagramma viene quindi da un evento reale del kernel, non da un modello.

### La memoria, per ora minima

Ogni processo ha la sua tabella delle pagine Sv39, ma solo perché `fork` ne ha bisogno:

- il kernel è mappato in ogni processo, senza il bit U, quindi il programma non può toccarlo;
- la memoria utente sta nel secondo gigabyte (codice da `0x40001000`, stack sotto `0x80000000`);
- un accesso a un indirizzo non mappato termina il processo con "page fault".

Il blocco 2 renderà tutto questo osservabile e didattico (lezioni 4-9).

### In che ordine leggere il codice

1. `kernel/proc.h`: com'è fatto un processo
2. `user/sh.c`, funzione `runline`: fork, exec e wait visti dall'utente
3. `kernel/trap.c`: limited direct execution
4. `kernel/kernelvec.S` e `kernel/swtch.S`: l'assembly, breve
5. `scheduler()` in `kernel/proc.c`
6. `kernel/sched_rr.c`, poi `kernel/sched_mlfq.c`

## Mappa dei file

```text
kernel/
  entry.S         boot: OpenSBI salta qui in modalità supervisor
  main.c          inizializzazione
  kernelvec.S     ingresso delle trap (dal kernel e dall'utente) e ritorno all'utente
  trap.c          chiamate di sistema, timer, eccezioni: "limited direct execution" (cap. 6)
  swtch.S         il context switch (cap. 6)
  proc.c          processi, fork/exit/wait, sleep/wakeup, ciclo dello scheduler (cap. 4-6)
  sched.c         interfaccia delle politiche, sysctl
  sched_fifo.c    FIFO                          (cap. 7)
  sched_sjf.c     SJF e STCF                    (cap. 7)
  sched_rr.c      round robin                   (cap. 7)
  sched_mlfq.c    MLFQ con le 5 regole del libro (cap. 8)
  sched_lottery.c lottery                       (cap. 9)
  exec.c          caricatore ELF (cap. 5)
  vm.c            paginazione Sv39, minima      (cap. 18-20, approfondita nel blocco 2)
  kalloc.c        allocatore di pagine fisiche  (cap. 17)
  syscall.c       tabella delle chiamate di sistema
  console.c       lettura di una riga dalla UART
  uart.c, sbi.c, printf.c, string.c
include/syscall.h numeri delle chiamate di sistema e chiavi di sysctl
lib/format.c      printf condiviso tra kernel e programmi utente
user/             init, shell e programmi, con una piccola libc
tools/gantt.py    traccia -> Gantt ASCII/HTML + metriche + comando OSTEP equivalente
tools/run.sh      esegue una demo in QEMU senza interazione
demos/            gli script delle demo
```

## Capitoli di OSTEP e componenti di GlassOS

Ogni capitolo di OSTEP, la parte di GlassOS che lo implementa e come osservarla.
La colonna **riga `[boot]`** indica la riga che il componente stampa durante l'avvio,
dove compare anche il numero del capitolo (vedi [I messaggi di avvio](docs/internals-block1.it.md#che-cosa-si-vede-allavvio)).

### Già implementati (blocco 1)

| Cap. | Argomento | Componente di GlassOS (file) | Riga `[boot]` | Come osservarlo | Homework OSTEP |
|---|---|---|---|---|---|
| 2 | Introduzione | il programma `cpu`: una CPU virtualizzata condivisa da più programmi | | `cpu A 3 & cpu B 3 & cpu C 3`, demo `virtualization.txt` | |
| 4 | Processi | `struct proc` e stati (`kernel/proc.h`), tabella dei processi `procs[]` (`kernel/proc.c`) | `proc` | `ps`, `trace on` | `process-run.py` |
| 5 | API dei processi | `kfork`, `kexit`, `kwait` (`kernel/proc.c`), `kexec` (`kernel/exec.c`), la shell (`user/sh.c`) | `exec`, `proc` | `forkdemo`, qualunque comando della shell | `fork.py` |
| 6 | Limited direct execution | `kernel/entry.S`, ingresso e uscita dalle trap (`kernel/kernelvec.S`, `kernel/trap.c`), chiamate di sistema (`kernel/syscall.c`, `user/usys.S`), timer (`kernel/sbi.c`), context switch (`kernel/swtch.S`) | `sbi`, `kernel`, `trap`, `timer`, `sched` | `trace on` (eventi RUN, PREEMPT), `make qemu-gdb` | |
| 7 | Scheduling | interfaccia delle politiche (`kernel/sched.h`, `kernel/sched.c`), `sched_fifo.c`, `sched_sjf.c` (SJF, STCF), `sched_rr.c`; metriche in `tools/gantt.py` | `sched` | `sched fifo` / `sjf` / `stcf` / `rr`, demo `fifo-sjf.txt`, `rr.txt` | `scheduler.py` |
| 8 | MLFQ | `kernel/sched_mlfq.c` (le 5 regole, boost) | `sched` | `sched mlfq ...`, demo `mlfq.txt` | `mlfq.py` |
| 9 | Lottery | `kernel/sched_lottery.c` | `sched` | `sched lottery ...`, demo `lottery.txt` | `lottery.py` |
| 13 | Spazi di indirizzamento | layout dello spazio utente (`kernel/param.h`), `uvmcreate` (`kernel/vm.c`), caricamento di segmenti e stack (`kernel/exec.c`) | `vm`, `proc` | la riga di avvio `pid 1 init` | |
| 17 | Gestione dello spazio libero | free list delle pagine (`kernel/kalloc.c`), solo pagine da 4 KB | `kalloc` | pagine libere in `ps` | |
| 18 | Paginazione | tabelle Sv39, `walk`, bit delle PTE (`kernel/vm.c`, `kernel/riscv.h`) | `vm` | `make qemu-gdb` | |
| 19 | TLB | solo lo svuotamento: `sfence.vma` in `kvmuse` (`kernel/vm.c`) a ogni cambio di processo | | | |
| 20 | Tabelle più piccole | tabelle a 3 livelli, gigapagine per il kernel (`kernel/vm.c`) | `vm` | | |
| 36 | Dispositivi di I/O | UART 16550 in polling (`kernel/uart.c`), console (`kernel/console.c`) | `uart` | | |

### Previsti (blocchi 2-5)

| Cap. | Argomento | Blocco | Componente previsto | Homework OSTEP |
|---|---|---|---|---|
| 10 | Scheduling multiprocessore | 3 | più CPU, code per CPU | `multi.py` |
| 14 | API della memoria | 2 | `sbrk`, `malloc` utente | |
| 15 | Traduzione degli indirizzi | 2 | modalità base & bounds | `relocation.py` |
| 16 | Segmentazione | 2 | modalità segmentazione (codice, heap, stack) | `segmentation.py` |
| 17 | Gestione dello spazio libero | 2 | `malloc` con first, best e worst fit, coalescing | `malloc.py` |
| 18 | Paginazione | 2 | `vmmap`, eventi di traduzione nella traccia | `paging-linear-translate.py` |
| 19 | TLB | 2 | TLB gestita dal software, con contatori dei miss | `tlb.c` |
| 20 | Tabelle più piccole | 2 | `ptstat`: dimensione della tabella lineare e di quella multilivello | `paging-multilevel-translate.py` |
| 21-22 | Swapping | 2 | paginazione su richiesta, swap, FIFO / LRU / clock / random | `mem.c`, `paging-policy.py` |
| 26-27 | Thread | 3 | `clone`, thread utente, contatore condiviso senza lock | `x86.py`, `threads-api` |
| 28 | Lock | 3 | lock test-and-set, ticket, con yield, che dormono | `x86.py` |
| 29 | Strutture dati con lock | 3 | contatore preciso e approssimato, lista, hash table | |
| 30 | Condition variable | 3 | `cv_wait` / `cv_signal`, produttore e consumatore | `threads-cv` |
| 31 | Semafori | 3 | semafori costruiti su lock e CV | `threads-sema` |
| 32 | Bug di concorrenza | 3 | rilevatore di deadlock sul grafo dell'ordine dei lock | `threads-bugs` |
| 36 | Dispositivi di I/O | 4 | UART con interrupt, virtio-blk con DMA | |
| 37 | Dischi | 4 | modello di seek e rotazione, FIFO / SSTF / SCAN | `disk.py` |
| 38 | RAID | 4 | RAID 0 / 1 / 4 / 5, guasto simulato di un disco | `raid.py` |
| 39 | File e directory | 5 | `open`, `read`, `write`, `link`, `unlink`, file descriptor | |
| 40 | Implementazione del file system | 5 | vsfs: superblock, bitmap, inode, `fsdump` | `vsfs.py` |
| 41 | FFS | 5 | allocazione per gruppi di cilindri | `ffs.py` |
| 42 | Consistenza dopo un crash | 5 | journaling, crash simulato, `fsck` | `fsck.py` |

## Prossimi blocchi

1. ~~Lezioni 1-3: processi e scheduling~~
2. Lezioni 4-9: base & bounds emulato, segmentazione, free list, paging, TLB software, swap
3. Lezioni 10-15: più CPU, lock, strutture dati concorrenti, condition variable, semafori, rilevatore di deadlock
4. Lezioni 16-18: driver, modello del disco e scheduling del disco, RAID
5. Lezioni 19-22: file e directory, vsfs, FFS, journaling e fsck
