*[English](lab-replace.md) | Italiano*

# Laboratorio: due politiche di rimpiazzamento

> Tutti i comandi si danno dalla cartella `block2` del repository.

**Capitolo di OSTEP:** 22 (lo swap: le politiche).
**Prerequisiti:** [dispensa](internals-block2.it.md), §5 (lo swap), in
particolare §5.4 (il page fault, dallo swap) e §5.5 (le politiche).
**Tempo:** circa 2 ore.

GlassOS ha cinque politiche di rimpiazzamento delle pagine: `fifo`, `lru`,
`opt`, `clock` e `random`. Ognuna è un plugin: una funzione che guarda la
tabella dei frame e sceglie la vittima. Ne aggiungerete altre due, entrambe
dall'homework del capitolo 22 (`paging-policy.py -p MRU` e `-p UNOPT`), e le
confronterete con il simulatore riferimento per riferimento.

- **MRU** (most recently used) butta fuori la pagina usata *per ultima*:
  l'opposto di LRU.
- **UNOPT** butta fuori la pagina che verrà usata *per prima*: l'opposto di
  OPT, e quindi la peggiore politica possibile.

Nessuna delle due si usa in un sistema vero, ma tutte e due insegnano
qualcosa: MRU è perfetta per un tipo di accessi su cui LRU fallisce del
tutto, e UNOPT è il limite inferiore che, con OPT, racchiude ogni politica
possibile.

## Come verificare il lavoro

Il programma `repltest` è già nel sistema. Esegue tre sequenze di
riferimenti con ogni politica e confronta i miss con quelli di
`paging-policy.py`:

```bash
make demo D=demos/lab-replace.txt
```

oppure il comando `repltest` nella shell di `make qemu`. Prima di
cominciare stampa 9 OK per FIFO, LRU e OPT e `not implemented` per MRU e
UNOPT; alla fine deve stampare `repltest: 15 OK, 0 FAIL`.

Se il kernel va in panic (`*** PANIC`), QEMU resta bloccato: in `make qemu`
si esce con Ctrl-A e poi x; `make demo` si ferma da solo dopo 5 minuti.

## Come è fatta una politica

Leggete `kernel/replace.c` e `kernel/swap.h`. Una politica è una
`struct repl_policy`:

```c
struct repl_policy {
  const char *name;                            // il nome per "vm replace="
  struct frame *(*pick)(struct proc *faulting);  // sceglie la vittima
  int byref;                                   // come vengono tracciati i frame
};
```

`pick` viene chiamata da `getframe` (`kernel/swap.c`) quando tutti i frame
sono occupati. Riceve il processo che ha fatto il page fault e restituisce
uno dei frame in uso (`frames[i].p != 0`). Ogni `struct frame` ha ciò che
serve alle politiche: `loaded` (quando la pagina è entrata, per FIFO),
`lastref` (il suo ultimo riferimento, per LRU), `use` (il bit di uso, per
clock). I due tempi vengono da `refclock`, che conta i riferimenti.

## Esercizio 1: MRU

Usate il numero **5** (`RP_MRU`). Servono modifiche in cinque file:

1. `include/syscall.h`: `RP_MRU` e `RP_COUNT`;
2. `kernel/replace.c`: la funzione `mru_pick` e la `struct repl_policy mru_repl`;
3. `kernel/swap.h`: la dichiarazione `extern`, perché `swap.c` la veda;
4. `kernel/swap.c`: l'array `policies[]`. L'indice in questo array è il
   numero che `vm replace=` manda con `SC_REPLACE`: dove deve andare
   `mru_repl`?
5. `user/sh.c`: il nome, perché `vm replace=mru` funzioni, e l'help.

Suggerimento: partite da `lru_pick`. È un carattere.

**Verifica:** la riga `[boot] swap` deve elencare `mru`, e `repltest` deve
stampare tre OK per MRU.

Domande:

1. Sul ciclo di 5 pagine con 4 frame, LRU ha lo 0% di hit e MRU il 60%,
   come OPT. Perché? Disegnate i frame per i primi dieci riferimenti.
2. Trovate una sequenza breve su cui MRU va molto peggio di LRU. Che tipo di
   programma si comporta così?

## Esercizio 2: UNOPT

Usate il numero **6** (`RP_UNOPT`), con gli stessi cinque passi.

UNOPT deve conoscere il futuro, come OPT. Leggete `opt_pick`: il processo
che ha fatto il page fault ha dato al kernel i suoi riferimenti futuri
(`p->future`, impostati con `SC_FUTURE` da `refs` e da `repltest`), e
`p->refs` dice quanti ne ha già fatti. UNOPT sceglie la pagina il cui
prossimo riferimento è il *più vicino*.

Due dettagli decidono se otterrete lo stesso output di `paging-policy.py`:

- **le pagine degli altri processi**: `opt_pick` le considera mai più
  usate. Che cosa deve farne UNOPT?
- **i pareggi**: due pagine che non verranno più usate sono alla stessa
  "distanza". Leggete il codice di UNOPT in `paging-policy.py`: quale
  sceglie, la prima in ordine di caricamento o l'ultima? (OPT sceglie
  l'ultima: confrontate `>=` e `<`.)

**Verifica:** `repltest: 15 OK, 0 FAIL`.

Domande:

3. A che cosa serve una politica che nessuno userebbe? Che cosa dicono OPT e
   UNOPT dello hit rate di qualunque altra politica sulla stessa sequenza?
4. Sul ciclo di 5 pagine UNOPT ottiene lo stesso 0% di LRU e FIFO. È un
   caso?

## Esercizio 3: il confronto con `paging-policy.py`

La demo esegue anche `refs` con `trace on`, e `tools/paging.py` ricostruisce
l'output di `paging-policy.py` dagli eventi `REF`, con il comando da dare al
simulatore (§5.6 della dispensa):

```
== Experiment 1: replace=mru frames=4, pid 19 ==
Access: 0  MISS LRU ->          [0] <- MRU Replaced:- [Hits:0 Misses:1]
...
Same experiment in OSTEP (vm-beyondphys-policy):
  ./paging-policy.py -a 0,1,2,3,4,0,1,2,3,4,0,1,2,3,4,0,1,2,3,4 -p MRU -C 4 -c
```

Eseguite lo stesso comando nell'homework di OSTEP e confrontate i due
output riga per riga: hit, miss e vittime devono coincidere, e così pure la
lista dei frame fra `->` e `<-`. Se le vittime sono giuste ma la lista è in
un altro ordine, guardate il campo `byref`: che cosa tiene `paging-policy.py`
nella sua lista per MRU?

Poi:

5. Eseguite `refs 3,7,1,3,0,5,7,2,1,3,4,5,0,1,7,6,2,3,1,5` con 4 frame e
   tutte e sette le politiche (`vm frames=4 replace=...`). Ordinatele per hit
   rate. Dove cadono clock e random, fra UNOPT e OPT?

## Per andare oltre

- **L'anomalia di Belady** (§22.4): con FIFO, `refs 1,2,3,4,1,2,5,1,2,3,4,5`
  dà più miss con 4 frame che con 3. Verificatelo. Perché con LRU non può
  succedere (la *stack property*)?
- **LFU** (least frequently used): contate i riferimenti di ogni frame. Che
  cosa succede a una pagina usata moltissimo all'inizio e poi mai più?
  `paging-policy.py` non ha LFU: come verifichereste la vostra
  implementazione?
- **Aging**: un'approssimazione di LRU che usa solo il bit di uso, come lo
  dà l'hardware vero (OSTEP §22.8). A ogni tick si sposta un contatore a
  destra e si mette il bit di uso nel suo bit più alto.

## La soluzione

La soluzione non è in questo repository: chiedetela al docente.
