*English | [Italiano](lab-replace.it.md)*

# Lab: two replacement policies

> All commands are run from the `block2` folder of the repository.

**OSTEP chapter:** 22 (swapping: the policies).
**Prerequisites:** [handout](internals-block2.md), §5 (swapping), in particular
§5.4 (the page fault, from swap) and §5.5 (the policies).
**Time:** about 2 hours.

GlassOS has five page replacement policies: `fifo`, `lru`, `opt`, `clock` and
`random`. Each one is a plugin: a function that looks at the frame table and
chooses the victim. You will add two more, both from the homework of chapter
22 (`paging-policy.py -p MRU` and `-p UNOPT`), and compare them with the
simulator reference by reference.

- **MRU** (most recently used) throws out the page used *last*: the opposite
  of LRU.
- **UNOPT** throws out the page that will be used *soonest*: the opposite of
  OPT, and therefore the worst possible policy.

Neither is used in a real system, but both teach something: MRU is perfect
for one access pattern where LRU fails completely, and UNOPT is the lower
bound that, with OPT, encloses every possible policy.

## How to check your work

The `repltest` program is already in the system. It runs three reference
strings with each policy and compares the misses with those of
`paging-policy.py`:

```bash
make demo D=demos/lab-replace.txt
```

or the `repltest` command in the shell of `make qemu`. Before you start, it
prints 9 OKs for FIFO, LRU and OPT and `not implemented` for MRU and UNOPT;
at the end it must print `repltest: 15 OK, 0 FAIL`.

If the kernel panics (`*** PANIC`), QEMU stays stuck: in `make qemu` exit
with Ctrl-A then x; `make demo` stops by itself after 5 minutes.

## How a policy is made

Read `kernel/replace.c` and `kernel/swap.h`. A policy is a
`struct repl_policy`:

```c
struct repl_policy {
  const char *name;                            // the name for "vm replace="
  struct frame *(*pick)(struct proc *faulting);  // chooses the victim
  int byref;                                   // how the frames are traced
};
```

`pick` is called by `getframe` (`kernel/swap.c`) when all the frames are
taken. It receives the process that faulted and returns one of the frames
in use (`frames[i].p != 0`). Each `struct frame` has what the policies need:
`loaded` (when the page came in, for FIFO), `lastref` (its last reference,
for LRU), `use` (the use bit, for clock). Both times come from `refclock`,
which counts the references.

## Exercise 1: MRU

Use number **5** (`RP_MRU`). You need changes in five files:

1. `include/syscall.h`: `RP_MRU` and `RP_COUNT`;
2. `kernel/replace.c`: the function `mru_pick` and the `struct repl_policy mru_repl`;
3. `kernel/swap.h`: the `extern` declaration, so that `swap.c` sees it;
4. `kernel/swap.c`: the `policies[]` array. The index in this array is the
   number that `vm replace=` sends with `SC_REPLACE`: where must `mru_repl`
   go?
5. `user/sh.c`: the name, so that `vm replace=mru` works, and the help.

Hint: start from `lru_pick`. It is one character.

**Check:** the `[boot] swap` line must list `mru`, and `repltest` must print
three OKs for MRU.

Questions:

1. On the loop of 5 pages with 4 frames, LRU gets 0% hits and MRU 60%, the
   same as OPT. Why? Draw the frames for the first ten references.
2. Find a short reference string on which MRU does much worse than LRU.
   What kind of program behaves like that?

## Exercise 2: UNOPT

Use number **6** (`RP_UNOPT`), with the same five steps.

UNOPT needs to know the future, like OPT. Read `opt_pick`: the faulting
process has given the kernel its future references (`p->future`, set with
`SC_FUTURE` by `refs` and `repltest`), and `p->refs` says how many it has
already made. UNOPT chooses the page whose next reference is the *nearest*.

Two details decide whether you get the same output as `paging-policy.py`:

- **the pages of other processes**: `opt_pick` counts them as never used
  again. What should UNOPT do with them?
- **ties**: two pages that will never be used again are at the same
  "distance". Read the UNOPT code in `paging-policy.py`: which one does it
  choose, the first in load order or the last? (OPT chooses the last:
  compare `>=` and `<`.)

**Check:** `repltest: 15 OK, 0 FAIL`.

Questions:

3. Why is a policy that nobody would use useful? What do OPT and UNOPT tell
   you about the hit rate of any other policy on the same string?
4. On the loop of 5 pages UNOPT gets the same 0% as LRU and FIFO. Is it a
   coincidence?

## Exercise 3: the comparison with `paging-policy.py`

The demo also runs `refs` with `trace on`, and `tools/paging.py` rebuilds
the output of `paging-policy.py` from the `REF` events, with the command to
run in the simulator (§5.6 of the handout):

```
== Experiment 1: replace=mru frames=4, pid 19 ==
Access: 0  MISS LRU ->          [0] <- MRU Replaced:- [Hits:0 Misses:1]
...
Same experiment in OSTEP (vm-beyondphys-policy):
  ./paging-policy.py -a 0,1,2,3,4,0,1,2,3,4,0,1,2,3,4,0,1,2,3,4 -p MRU -C 4 -c
```

Run the same command in the OSTEP homework and compare the two outputs line
by line: hits, misses and victims must be the same, and so must the list of
frames between `->` and `<-`. If the victims are right but the list is in
another order, look at the `byref` field: what does `paging-policy.py` keep
in its list for MRU?

Then:

5. Run `refs 3,7,1,3,0,5,7,2,1,3,4,5,0,1,7,6,2,3,1,5` with 4 frames and all
   seven policies (`vm frames=4 replace=...`). Sort them by hit rate. Where
   do clock and random fall, between UNOPT and OPT?

## Going further

- **Belady's anomaly** (§22.4): with FIFO, `refs 1,2,3,4,1,2,5,1,2,3,4,5`
  gives more misses with 4 frames than with 3. Check it. Why can it not
  happen with LRU (the *stack property*)?
- **LFU** (least frequently used): count the references of each frame. What
  happens to a page that was used a lot at the beginning and never again?
  `paging-policy.py` has no LFU: how would you check your implementation?
- **Aging**: an approximation of LRU that uses only the use bit, as real
  hardware gives it (OSTEP §22.8). At every tick, shift a counter right and
  put the use bit in its top bit.

## The solution

The solution is not in this repository: ask your instructor.
