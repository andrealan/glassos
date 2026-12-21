*English | [Italiano](lab-buddy.it.md)*

# Lab: a buddy allocator

> All commands are run from the `block2` folder of the repository.

**OSTEP chapter:** 17 (free-space management), §17.4 (other approaches:
segregated lists and the buddy allocator).
**Prerequisites:** [handout](internals-block2.md), §8 (free-space
management) and the `falloc` experiments.
**Time:** about 2 hours.

`falloc` and `malloc` keep a list of free chunks of any size: to allocate
they search the list, to free they look for the neighbors to coalesce. The
**buddy allocator** gives up some memory to make both operations simple:

- the memory is a block of 2^N bytes, and every block has a size that is a
  power of two;
- a request of n bytes gets the smallest block of 2^k ≥ n. If there is no
  free block of order k, a larger one is split in two halves, the two
  *buddies*, and so on down to order k;
- when a block is freed, if its buddy is free too the two are joined into
  the block of the order above, and so on up.

The trick is that a block's buddy is found with one operation on its
address, without searching anything. You will write the two functions that
make it work, in user space, on an arena of 64 KB taken with `sbrk`.

## The code

`user/buddy.h` is the interface; `user/buddy.c` already has the data
structures and the helper functions. Read it all before you start:

- `freelist[k]`: the free blocks of order k (from `BMINORDER` = 5, 32 bytes,
  to `BMAXORDER` = 16, 64 KB), in a doubly linked list that lives inside
  the free blocks, like the free list of `falloc`;
- `ord[]` and `used[]`: for each 32-byte piece of the arena, the order of
  the block that starts there (0 if none) and whether it is allocated.
  They are what tells `bfree` the size of a block, without a header in
  front of it;
- `mark`, `unmark`, `push`, `listdel`, `pop`: they keep the lists and the
  two arrays consistent. Use them, and the arrays stay right;
- `border`, `bfreecount`, `boffset`, `bdump`: ready, for the tests and to
  look inside.

Only `balloc` and `bfree` are missing: today they do nothing.

## How to check your work

```bash
make demo D=demos/lab-buddy.txt
```

or `buddytest` in the shell of `make qemu`. Before you start it prints
`buddytest: 11 OK, 9 FAIL` (the tests that pass check that nothing breaks
when nothing is allocated); at the end it must print
`buddytest: 20 OK, 0 FAIL`. `buddytest show` runs the example of §17.4 and
prints the blocks after each step; `buddytest frag` measures fragmentation.

## Exercise 1: `balloc`

1. Find k: the smallest order with 2^k ≥ n, but not less than `BMINORDER`.
   If n is 0 or larger than the arena, return 0.
2. Find the smallest order j ≥ k whose free list is not empty. If there is
   none, return 0.
3. Take a block of order j and, while j > k, split it: the upper half goes
   to the free list of order j-1, you keep the lower one.
4. Mark the block as allocated, of order k, and return it.

**Check:** the first test of `buddytest` (`balloc(7 KB)` gets the block of
8 KB at offset 0, and the free blocks are one of 8, one of 16 and one of
32 KB, as in Figure 17.8 of the book) and the tests on the limits.

## Exercise 2: `bfree`

1. If p is not the start of an allocated block (`border` tells you), do
   nothing: a wrong pointer must not damage the arena.
2. While the block is smaller than the arena, compute the offset of its
   buddy: for a block of order k at offset o, it is `o ^ (1 << k)`. If the
   buddy is a free block of order k, take it out of its list and join it:
   the joined block starts at the lower of the two offsets, and has order
   k+1.
3. Put the result in its free list.

**Check:** `buddytest: 20 OK, 0 FAIL`.

Questions:

1. Why does the XOR with 2^k give the buddy? Draw the offsets of the blocks
   of 8 KB inside 32 KB. Why does it work only because every block of 2^k
   bytes starts at an offset that is a multiple of 2^k (test 4 checks it)?
2. To join, it is not enough that the buddy is free: it must be free *and of
   order k*. Find a case in which the buddy's offset is the start of a free
   block of a smaller order. What would go wrong?
3. How many steps do `balloc` and `bfree` take at most, with an arena of
   2^16 and blocks of 2^5? Compare with `falloc` in §8.5 of the handout:
   how many elements did an allocation search there?

## Exercise 3: the price

Run `buddytest frag`:

```
internal fragmentation: 44 blocks, 45528 bytes asked, 64000 given: 28% wasted inside the blocks
external fragmentation: 2048 blocks of 32 bytes, one in two freed: 32 KB free, and balloc(64) returns 0
```

4. Where does the 28% go? Which requests waste the most, and how much at
   worst (try a request of 2^k + 1 bytes)?
5. The buddy allocator has not eliminated external fragmentation: half the
   arena is free and a request for 64 bytes fails. Why? Why can the free
   blocks of 32 bytes not be joined?
6. Linux uses a buddy allocator for physical pages (orders from 0, one page,
   to 10, 4 MB). GlassOS's `kalloc` gives only single pages, but the segment
   memory of lecture 5 hands out *contiguous* pages. If it used a buddy
   allocator instead of `vm fit=`, how much would a heap of 200 KB take?
   What would it gain?

## Going further

- **A header instead of `ord[]`**: store the order in the first bytes of
  each block, as `falloc -H` does. What happens to a request of exactly
  4096 bytes?
- **Segregated lists and slab** (§17.4): for objects that are all the same
  size (the `struct proc` of the kernel, for example), a list per size, with
  no splitting and no joining. Where would GlassOS use one?
- An arena that is not a power of two (for example 48 KB): how do you start?

## The solution

The solution is not in this repository: ask your instructor.
