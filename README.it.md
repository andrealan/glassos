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
- [Dispensa sugli internals](docs/internals-block1.it.md): come funziona dentro il blocco 1, nell'ordine di OSTEP: avvio, processi, limited direct execution, scheduling, memoria, chiamate di sistema e UART; ogni sezione con domande di ripasso e risposte, più mappa dei file, strutture dati e glossario
- [Laboratorio: una nuova chiamata di sistema](docs/lab-syscall.it.md): `getppid`, `getprocinfo` e il costo di una chiamata di sistema, verificati dal programma `systest`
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
| `lab-syscall.txt` | 3 | Esegue `systest`, il verificatore del [laboratorio sulle chiamate di sistema](docs/lab-syscall.it.md) |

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
(capitoli 4-9). In breve:

```
┌─────────────────────────────────────────┐
│ U-mode   init, sh, job, cpu ...         │  programmi utente
├─────────────────────────────────────────┤
│ S-mode   kernel GlassOS                 │  il "nostro" sistema operativo
├─────────────────────────────────────────┤
│ M-mode   OpenSBI (il firmware)          │  fa da BIOS: timer, spegnimento
├─────────────────────────────────────────┤
│ QEMU     una macchina RISC-V emulata    │  CPU, 128 MB di RAM, UART
└─────────────────────────────────────────┘
```

- **Avvio.** OpenSBI salta al kernel a `0x80200000`; `main()` inizializza i
  componenti uno alla volta, ognuno stampa una riga `[boot]` con il suo
  capitolo di OSTEP, poi crea `init`, che avvia la shell.
- **Processi** (cap. 4-5). Un processo è una `struct proc` in una tabella da 32;
  `fork`, `exec`, `exit` e `wait` funzionano come in Unix, e la shell è costruita su di esse.
- **Limited direct execution** (cap. 6). I programmi girano in U-mode
  direttamente sulla CPU; le chiamate di sistema, il timer a 100 Hz e gli
  errori riportano la CPU al kernel con una trap, e `swtch` cambia processo.
- **Scheduling** (cap. 7-9). La politica è un plugin con cinque funzioni; FIFO,
  SJF, STCF, RR, MLFQ e lotteria si cambiano mentre il sistema gira.
- **Osservare.** Con `trace on` ogni decisione del kernel stampa una riga;
  `tools/gantt.py` trasforma la traccia in un diagramma di Gantt e nelle metriche del capitolo 7.
- **Memoria** (cap. 13, 17-20), per ora minima: una lista di pagine libere e
  una tabella delle pagine Sv39 per processo. Il blocco 2 la amplierà.

Tutti i dettagli, con il codice, gli indirizzi reali, i diagrammi e le domande
di ripasso, sono nella [dispensa sugli internals](docs/internals-block1.it.md):
[avvio](docs/internals-block1.it.md#2-lavvio) ·
[processi](docs/internals-block1.it.md#3-i-processi-cap-4-5) ·
[limited direct execution](docs/internals-block1.it.md#4-limited-direct-execution-cap-6) ·
[scheduling](docs/internals-block1.it.md#5-lo-scheduling-cap-7-9) ·
[memoria](docs/internals-block1.it.md#6-la-memoria-cap-13-17-20) ·
[chiamate di sistema e UART](docs/internals-block1.it.md#7-chiamate-di-sistema-interrupt-e-uart-cap-6-36).

**In che ordine leggere il codice:** `kernel/proc.h` → `user/sh.c`
(funzione `runline`) → `kernel/trap.c` → `kernel/kernelvec.S` e
`kernel/swtch.S` → `scheduler()` in `kernel/proc.c` → `kernel/sched_rr.c` →
`kernel/sched_mlfq.c`.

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
include/procinfo.h la struttura di getprocinfo() del laboratorio
lib/format.c      printf condiviso tra kernel e programmi utente
user/             init, shell e programmi, con una piccola libc
tools/gantt.py    traccia -> Gantt ASCII/HTML + metriche + comando OSTEP equivalente
tools/run.sh      esegue una demo in QEMU senza interazione
demos/            gli script delle demo
```

## Capitoli di OSTEP e componenti di GlassOS

Ogni capitolo di OSTEP, la parte di GlassOS che lo implementa e come osservarla.
La colonna **riga `[boot]`** indica la riga che il componente stampa durante l'avvio,
dove compare anche il numero del capitolo (vedi [I messaggi di avvio](docs/internals-block1.it.md#24-che-cosa-si-vede-allavvio)).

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
