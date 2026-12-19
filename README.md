# GlassOS

Un sistema operativo giocattolo "di vetro", per mostrare dal vivo i concetti di
[OSTEP](https://pages.cs.wisc.edu/~remzi/OSTEP/). Gira su RISC-V a 64 bit
dentro QEMU, è scritto in C (circa 2000 righe di kernel) e ogni evento
importante esce sulla seriale come riga di traccia. Uno script Python
trasforma la traccia in un diagramma di Gantt e nelle metriche del libro,
e stampa il comando del simulatore OSTEP che modella lo stesso esperimento.

Questo è il **blocco 1** (lezioni 1-3): processi, `fork/exec/wait`, trap,
timer, context switch e cinque politiche di scheduling intercambiabili a caldo.

## Requisiti

Ubuntu/Debian:

```bash
sudo apt install gcc-riscv64-unknown-elf qemu-system-misc python3 make
```

macOS (Homebrew): il compilatore si chiama `riscv64-elf-gcc`, quindi va passato il prefisso a make.

```bash
brew install riscv64-elf-gcc qemu
```

```bash
make TOOLPREFIX=riscv64-elf- qemu
```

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

Le demo pronte stanno in `demos/` ed eseguono una sequenza di comandi:

```bash
make demo D=demos/fifo-sjf.txt
```

Ogni demo stampa il Gantt nel terminale e crea `out/<demo>.log` (l'output
completo) e `out/<demo>.html` (il Gantt grafico, da proiettare in aula).

| Demo | Lezione | Cosa mostra |
|---|---|---|
| `virtualizzazione.txt` | 1-2 | `cpu A & cpu B & cpu C` (OSTEP cap. 2), `forkdemo` (cap. 5), `ps` |
| `fifo-sjf.txt` | 3 | Il convoy effect di FIFO e come lo risolve SJF (cap. 7) |
| `rr.txt` | 3 | Tempo di risposta contro turnaround: SJF, RR con quanto 1 e 5 (cap. 7) |
| `mlfq.txt` | 3 | Retrocessione, starvation, boost, job che inganna lo scheduler (cap. 8, fig. 8.3-8.6) |
| `lottery.txt` | 3 | Biglietti, unfairness e job lunghi contro job corti (cap. 9, fig. 9.2) |

Per scrivere una demo nuova basta un file di testo con i comandi della shell.
Le righe che iniziano con `#` sono commenti e compaiono nel log.

## I comandi della shell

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

## Come è fatto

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
user/             init, shell e programmi, con una piccola libc
tools/gantt.py    traccia -> Gantt ASCII/HTML + metriche + comando OSTEP equivalente
tools/run.sh      esegue una demo in QEMU senza interazione
demos/            gli script delle demo
```

### Una politica di scheduling è un plugin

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

Aggiungere una politica è un buon esercizio. Per esempio lo stride
scheduling (cap. 9.6) richiede un file `kernel/sched_stride.c`, una voce in
`policies[]` in `sched.c` e una in `polnames[]` in `user/sh.c`.

### Il formato della traccia

```text
@ t=1203 cpu=0 RUN pid=3 level=1
@ t=1205 cpu=0 PREEMPT pid=3
@ t=1205 cpu=0 PRIO pid=3 level=2
```

Eventi: `POLICY`, `BATCH`, `SPAWN`, `ARRIVE`, `EXEC`, `RUN`, `PREEMPT`,
`YIELD`, `BLOCK`, `WAKE`, `EXIT`, `PRIO`, `BOOST`, `LOTTERY`.
Il campo `cpu` è già pronto per il blocco 3, quando le CPU saranno più di una.

### Scelte didattiche da conoscere

- **Una CPU, kernel non interrompibile.** Il kernel gira con gli interrupt
  spenti (tranne nel ciclo idle), quindi non servono lock. È voluto: nel
  blocco 3 si accendono più CPU e si vede cosa si rompe.
- **Il "cancello" della shell.** `A & B & C` crea tutti i processi tenendoli
  fermi, poi li rilascia insieme: così arrivano tutti al tempo 0, come nei
  simulatori. Senza, il timer potrebbe far partire A prima che B esista.
- **L'oracolo di SJF/STCF.** Lo scheduler non può conoscere la durata dei
  job: gliela dice la shell, leggendo gli argomenti di `job` e `iojob`.
  È lo stesso limite che il libro discute nel capitolo 7.
- **I burst dichiarati.** `job` e `iojob` dichiarano al kernel quanta CPU
  stanno per usare (`sysctl(SC_BURST)`). Così, se un job finisce proprio sul
  tick, il kernel non gli toglie la CPU un istante prima che chiami `exit`.
  Senza questa accortezza RR q=1 dà 60 invece di 59.
- **I programmi stanno nel kernel.** Non c'è ancora un file system: i
  programmi utente vengono incorporati nell'immagine (vedi `build/userprogs.S`).
- **La memoria virtuale è minima.** C'è solo quanto serve a dare a ogni
  processo il proprio spazio di indirizzamento per `fork`. Il kernel è
  mappato in ogni processo (senza il bit U); la memoria utente sta nel
  secondo gigabyte. Il blocco 2 la renderà osservabile.

## Debug

```bash
make qemu-gdb
```

In un altro terminale:

```bash
gdb-multiarch build/kernel.elf -ex 'target remote :1234'
```

`build/kernel.asm` contiene il disassemblato del kernel con il sorgente C.

## Prossimi blocchi

1. ~~Lezioni 1-3: processi e scheduling~~
2. Lezioni 4-9: base & bounds emulato, segmentazione, free list, paging, TLB software, swap
3. Lezioni 10-15: più CPU, lock, strutture dati concorrenti, condition variable, semafori, rilevatore di deadlock
4. Lezioni 16-18: driver, modello del disco e scheduling del disco, RAID
5. Lezioni 19-22: file e directory, vsfs, FFS, journaling e fsck
