*[English](demo-block1.md) | Italiano*

# Demo del blocco 1: guida per chi presenta

> Tutti i comandi si danno dalla cartella `block1` del repository.

Una demo di circa 15 minuti sui concetti delle lezioni 1-3 (OSTEP capitoli 2, 4-9).
È divisa in due parti:

- **Parte A, dal vivo (5 minuti):** scrivi i comandi nella shell di GlassOS.
- **Parte B, con i diagrammi di Gantt (10 minuti):** proietti la pagina HTML
  prodotta dallo script `demos/block1-tour.txt` e commenti un esperimento alla volta.

L'idea che regge tutta la demo: **prima di mostrare un risultato, chiedi al
pubblico di prevederlo**. I numeri giusti sono scritti qui sotto.

## Preparazione (prima della lezione)

Dalla cartella `glassos` (gli stessi comandi valgono su Mac e su Linux):

```bash
git pull
```

```bash
make demo D=demos/block1-tour.txt
```

Il comando esegue tutto il tour senza interazione e crea:

- `out/block1-tour.html`: i diagrammi di Gantt da proiettare nella parte B. Aprilo nel browser e lascialo pronto in una scheda;
- `out/block1-tour.log`: l'output completo.

Apri anche un terminale con caratteri grandi per la parte A.

## Parte A: dal vivo

Avvia GlassOS:

```bash
make qemu
```

**1. Il boot e i livelli di privilegio (cap. 6).**
Prima del prompt compaiono molte righe "Domain0", "Boot HART"…

> *Cosa dire:* "Questo non è ancora il nostro sistema operativo: è OpenSBI, il
> firmware in modalità Machine. Poi passa il controllo al kernel in modalità
> Supervisor, e il kernel avvia i programmi in modalità User. Sono i tre livelli
> di privilegio di RISC-V."

Poi arrivano le righe `[boot]` di GlassOS, una per componente, ognuna con il
suo capitolo di OSTEP.

> *Cosa dire:* "Ogni riga è un pezzo del kernel che si avvia, e accanto c'è il
> capitolo del libro che implementa: memoria (17-20), processi (4), scheduler
> (7-9), trap e timer (6). L'ultima dice che da qui in poi il kernel vive nel
> ciclo dello scheduler."

**2. I processi (cap. 4).**

```text
ps
```

> *Domanda:* "Il sistema è appena partito e non abbiamo lanciato niente: quanti
> processi ci sono?"
> *Risposta:* due. `init` (pid 1) è bloccato in `wait`, la shell `sh` (pid 2) è in esecuzione.

**3. La CPU virtualizzata (cap. 2).**

```text
cpu A 3 & cpu B 3 & cpu C 3
```

Le lettere escono alternate: A, B, C, A, B, C…

> *Cosa dire:* "C'è una sola CPU, ma ognuno dei tre programmi crede di averla
> tutta per sé. Il timer interrompe il programma ogni 10 ms e il kernel passa
> la CPU al successivo. È esattamente l'esempio del capitolo 2."

**4. fork e wait (cap. 5).**

```text
forkdemo
```

> *Domanda:* "Chi stampa per ultimo, il padre o il figlio?"
> *Risposta:* sempre il padre, perché chiama `wait()` e aspetta che il figlio finisca.

**5. Una riga di traccia (opzionale, 30 secondi).**

```text
trace on
job 3
trace off
```

> *Cosa dire:* "Ogni riga che inizia con `@` è una decisione del kernel: chi
> arriva, chi va in esecuzione, chi esce. Da queste righe ricostruiamo i
> diagrammi che vediamo adesso."

Chiudi con `halt` e passa alla pagina HTML.

## Parte B: i diagrammi di Gantt

Ogni esperimento della pagina `out/block1-tour.html` corrisponde a un passo dello
script. Leggi il comando, fai la domanda, poi scorri fino al diagramma.
Le unità di tempo sono tick: 1 tick = 10 ms.

### Esperimento 1: FIFO e il convoy effect (cap. 7)

`sched fifo`, poi `job 30 & job 5 & job 5`.

> *Domanda:* "Arriva prima il job lungo. Quanto aspettano i due job corti?"
> *Risposta:* 30 e 35 tick: aspettano tutto il job lungo, come le auto dietro un
> camion. Turnaround medio **35,00**, risposta media **21,67**.

### Esperimento 2: SJF (cap. 7)

`sched sjf`, stessi job.

> *Domanda:* "Che cosa cambia se eseguiamo prima i job corti?"
> *Risposta:* il turnaround medio scende da 35,00 a **18,33**. Il job lungo
> finisce comunque a 40, ma i corti finiscono a 5 e 10.
> *Da notare:* SJF deve conoscere la durata dei job. Qui gliela dice la shell
> (l'"oracolo"), mentre un sistema reale non la può sapere.

### Esperimento 3: round robin (cap. 7)

`sched rr q=1`, poi `job 20 & job 20 & job 20`.

> *Domanda:* "Tre job uguali, quanto di 1 tick: com'è il tempo di risposta? E il turnaround?"
> *Risposta:* risposta media **1,00** (ottima: tutti partono subito), turnaround
> medio **59,00** (pessimo: tutti finiscono alla fine). Con SJF gli stessi
> tre job darebbero turnaround 40,00. È il compromesso tra le due metriche.

### Esperimento 4: MLFQ (cap. 8)

`sched mlfq levels=3 q=2 allot=2 stay=1`, poi `job 30 & iojob 1 3 10`.

Nel diagramma ASCII le cifre 0, 1, 2 indicano a quale livello il job era in
esecuzione; nella pagina HTML i livelli hanno colori diversi.

> *Domanda:* "Lo scheduler non sa quale job è interattivo. Come lo scopre?"
> *Risposta:* dal comportamento. Il job lungo consuma tutto il suo allotment e
> scende 0 → 1 → 2. Il job che fa I/O usa 1 tick alla volta e resta sempre al
> livello 0: quando si sveglia passa subito davanti.

### Esperimento 5: la starvation (cap. 8)

Stessa configurazione, `job 20 & iojob 2 1 30 & iojob 2 1 30`.

> *Domanda:* "Che cosa succede al job lungo se ci sono due job interattivi?"
> *Risposta:* resta fermo per **120 tick**: finisce a 140, quando gli altri due
> hanno finito (a 122 e 124). I job interattivi si alternano al livello 0 e non
> lasciano mai la CPU libera.

### Esperimento 6: il boost (cap. 8, regola 5)

Stesso carico, ma con `boost=20`.

> *Domanda:* "Come si può impedire la starvation?"
> *Risposta:* ogni 20 tick tutti i job tornano al livello 0. Il job lungo riceve
> CPU a intervalli regolari e finisce a **90** invece che a 140.

### Esperimento 7: lottery (cap. 9)

`sched lottery q=1 seed=42`, poi `t=300 job 40 & t=100 job 40`.

> *Domanda:* "Due job uguali, uno con il triplo dei biglietti. Che parte della CPU riceve?"
> *Risposta:* circa il 75% finché sono entrambi in esecuzione. Finisce a **55**,
> l'altro a 80. L'unfairness è U = 55/80 = **0,69**.
> *Da notare:* è una media. Cambiando il seme (`seed=`) le estrazioni cambiano.
> Con job più lunghi l'unfairness si avvicina a 1 (demo `lottery.txt`).

## Chiusura (1 minuto)

> *Cosa dire:* "Ogni numero che avete visto viene da un kernel vero che gira su
> un processore RISC-V emulato, non da un modello. E coincide con i simulatori
> degli homework di OSTEP: sotto ogni diagramma c'è il comando per verificarlo."

Per chi vuole approfondire: il README spiega il codice, e la
[dispensa sugli internals](internals-block1.it.md) spiega come funziona tutto dentro, sezione per sezione, nell'ordine di OSTEP.
L'ordine di lettura consigliato parte da `kernel/proc.h` e `kernel/trap.c`.

## Se qualcosa va storto

| Problema | Soluzione |
|---|---|
| QEMU non risponde | Ctrl-A e poi x chiude QEMU |
| Un job lungo blocca la shell | aspetta che finisca, oppure Ctrl-A x e riavvia con `make qemu` |
| La pagina HTML manca | rilancia `make demo D=demos/block1-tour.txt` |
| Numeri diversi da quelli di questa guida | controlla di avere l'ultima versione con `git pull` |
