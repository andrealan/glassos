*[English](lab-buddy.md) | Italiano*

# Laboratorio: un allocatore buddy

> Tutti i comandi si danno dalla cartella `block2` del repository.

**Capitolo di OSTEP:** 17 (la gestione dello spazio libero), §17.4 (altri
approcci: liste separate e l'allocatore buddy).
**Prerequisiti:** [dispensa](internals-block2.it.md), §8 (la gestione dello
spazio libero) e gli esperimenti con `falloc`.
**Tempo:** circa 2 ore.

`falloc` e `malloc` tengono una lista di pezzi liberi di qualunque
dimensione: per allocare scorrono la lista, per liberare cercano i vicini da
unire. L'**allocatore buddy** rinuncia a un po' di memoria per rendere
semplici entrambe le operazioni:

- la memoria è un blocco di 2^N byte, e ogni blocco ha per dimensione una
  potenza di due;
- una richiesta di n byte riceve il blocco più piccolo di 2^k ≥ n. Se non
  c'è un blocco libero di ordine k, se ne divide uno più grande in due metà,
  i due *buddy* ("compagni"), e così via fino all'ordine k;
- quando un blocco viene liberato, se anche il suo buddy è libero i due si
  uniscono nel blocco dell'ordine superiore, e così via verso l'alto.

Il trucco è che il buddy di un blocco si trova con una sola operazione sul
suo indirizzo, senza cercare niente. Scriverete le due funzioni che lo fanno
funzionare, in spazio utente, su un'arena di 64 KB presa con `sbrk`.

## Il codice

`user/buddy.h` è l'interfaccia; `user/buddy.c` ha già le strutture dati e
le funzioni di servizio. Leggetelo tutto prima di cominciare:

- `freelist[k]`: i blocchi liberi di ordine k (da `BMINORDER` = 5, 32 byte,
  a `BMAXORDER` = 16, 64 KB), in una lista doppiamente concatenata che sta
  dentro i blocchi liberi, come la lista libera di `falloc`;
- `ord[]` e `used[]`: per ogni pezzo di 32 byte dell'arena, l'ordine del
  blocco che comincia lì (0 se nessuno) e se è allocato. Sono ciò che dice a
  `bfree` la dimensione di un blocco, senza un'intestazione davanti;
- `mark`, `unmark`, `push`, `listdel`, `pop`: tengono coerenti le liste e i
  due array. Usatele, e gli array restano giusti;
- `border`, `bfreecount`, `boffset`, `bdump`: pronte, per i test e per
  guardare dentro.

Mancano solo `balloc` e `bfree`: oggi non fanno niente.

## Come verificare il lavoro

```bash
make demo D=demos/lab-buddy.txt
```

oppure `buddytest` nella shell di `make qemu`. Prima di cominciare stampa
`buddytest: 11 OK, 9 FAIL` (i test che passano controllano che non si rompa
niente quando non c'è niente di allocato); alla fine deve stampare
`buddytest: 20 OK, 0 FAIL`. `buddytest show` esegue l'esempio del §17.4 e
stampa i blocchi dopo ogni passo; `buddytest frag` misura la
frammentazione.

## Esercizio 1: `balloc`

1. Trovate k: l'ordine più piccolo con 2^k ≥ n, ma non meno di
   `BMINORDER`. Se n è 0 o più grande dell'arena, restituite 0.
2. Trovate l'ordine j ≥ k più piccolo la cui lista libera non è vuota. Se
   non c'è, restituite 0.
3. Prendete un blocco di ordine j e, finché j > k, dividetelo: la metà alta
   va nella lista libera di ordine j-1, tenete quella bassa.
4. Segnate il blocco come allocato, di ordine k, e restituitelo.

**Verifica:** il primo test di `buddytest` (`balloc(7 KB)` riceve il blocco
da 8 KB all'offset 0, e i blocchi liberi sono uno da 8, uno da 16 e uno da
32 KB, come nella Figura 17.8 del libro) e i test sui limiti.

## Esercizio 2: `bfree`

1. Se p non è l'inizio di un blocco allocato (ve lo dice `border`), non
   fate niente: un puntatore sbagliato non deve rovinare l'arena.
2. Finché il blocco è più piccolo dell'arena, calcolate l'offset del suo
   buddy: per un blocco di ordine k all'offset o, è `o ^ (1 << k)`. Se il
   buddy è un blocco libero di ordine k, toglietelo dalla sua lista e unitelo:
   il blocco unito comincia al più basso dei due offset, e ha ordine k+1.
3. Mettete il risultato nella sua lista libera.

**Verifica:** `buddytest: 20 OK, 0 FAIL`.

Domande:

1. Perché lo XOR con 2^k dà il buddy? Disegnate gli offset dei blocchi da
   8 KB dentro 32 KB. Perché funziona solo perché ogni blocco di 2^k byte
   comincia a un offset multiplo di 2^k (lo controlla il test 4)?
2. Per unire non basta che il buddy sia libero: deve essere libero *e di
   ordine k*. Trovate un caso in cui all'offset del buddy comincia un blocco
   libero di ordine più piccolo. Che cosa andrebbe storto?
3. Quanti passi fanno al massimo `balloc` e `bfree`, con un'arena di 2^16 e
   blocchi di 2^5? Confrontate con `falloc` nel §8.5 della dispensa: quanti
   elementi guardava lì un'allocazione?

## Esercizio 3: il prezzo

Eseguite `buddytest frag`:

```
internal fragmentation: 44 blocks, 45528 bytes asked, 64000 given: 28% wasted inside the blocks
external fragmentation: 2048 blocks of 32 bytes, one in two freed: 32 KB free, and balloc(64) returns 0
```

4. Dove va il 28%? Quali richieste sprecano di più, e quanto al massimo
   (provate una richiesta di 2^k + 1 byte)?
5. L'allocatore buddy non ha eliminato la frammentazione esterna: metà
   dell'arena è libera e una richiesta di 64 byte fallisce. Perché? Perché i
   blocchi liberi da 32 byte non si possono unire?
6. Linux usa un allocatore buddy per le pagine fisiche (ordini da 0, una
   pagina, a 10, 4 MB). `kalloc` di GlassOS dà solo pagine singole, ma la
   memoria dei segmenti della lezione 5 distribuisce pagine *contigue*. Se
   usasse un allocatore buddy invece di `vm fit=`, quanto occuperebbe un heap
   da 200 KB? Che cosa guadagnerebbe?

## Per andare oltre

- **Un'intestazione invece di `ord[]`**: tenete l'ordine nei primi byte di
  ogni blocco, come fa `falloc -H`. Che cosa succede a una richiesta di
  esattamente 4096 byte?
- **Liste separate e slab** (§17.4): per oggetti tutti della stessa
  dimensione (la `struct proc` del kernel, per esempio), una lista per
  dimensione, senza dividere e senza unire. Dove la userebbe GlassOS?
- Un'arena che non è una potenza di due (per esempio 48 KB): come si
  comincia?

## La soluzione

La soluzione non è in questo repository: chiedetela al docente.
