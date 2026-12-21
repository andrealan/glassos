*English | [Italiano](lab-cow.it.md)*

# Lab: copy-on-write `fork`

> All commands are run from the `block2` folder of the repository.

**OSTEP chapters:** 23 (complete virtual memory systems: copy-on-write in
VAX/VMS and Linux), with 13 (the address space) and 5 (`fork`).
**Prerequisites:** [handout](internals-block2.md), §1 (regions), §3 (page
faults) and §7.5 (fork, exec and exit).
**Time:** about 4 hours.

Today `fork` copies the whole memory of the parent, page by page
(`uvmcopy` in `kernel/vm.c`). A process with 1 MB of heap costs 256 pages
and 256 copies of 4 KB at every `fork`, even if the child calls `exec` right
after and throws everything away. With **copy-on-write** (OSTEP §23.1 and
§23.2) the child receives a new page table that points to the *same*
physical pages, all read-only; a page is copied only when one of the two
processes writes it, and only that page.

You will touch the whole chain: the physical page allocator, the page
tables, the page fault handler and the functions with which the kernel
writes into user memory.

## How to check your work

The `cowtest` program is already in the system:

```bash
make demo D=demos/lab-cow.txt
```

or `cowtest` in the shell of `make qemu`. It reads the number of free
physical pages with `sysctl(SC_FREEPAGES)` to see what `fork` and the
writes after it really cost. Before you start it prints:

```
        fork of a process with 1024 KB of heap used 268 pages
  FAIL  fork used fewer than 32 pages (the copy would take more than 256)
  ...
  FAIL  the child's first write costs one page, the second one nothing
  ...
cowtest: 10 OK, 2 FAIL
```

At the end it must print `cowtest: 12 OK, 0 FAIL`. The other ten tests pass
already: they check that the copy-on-write does not break what works
today (each process sees only its own writes, no page is lost, the code
stays read-only).

`cowtest bench` measures 50 `fork` + `exit` + `wait` of a process with
1 MB of heap: write down the result before you start.

If the kernel panics (`*** PANIC`), QEMU stays stuck: in `make qemu` exit
with Ctrl-A then x; `make demo` stops by itself after 5 minutes.

**Scope.** The copy-on-write is for paging with swap and the TLB model off
(`vm frames=0 tlb=0`, the default). Heap pages managed by swap are copied
by `swapdup` as today, and pages of the segment memory (`vm seg=`) as well:
leave those two cases as they are.

## Exercise 1: reference counts

A shared page belongs to several page tables at once: it may be freed only
when the last one lets it go. In `kernel/kalloc.c` add a counter for each
physical page of RAM (RAM goes from `0x80000000` to `PHYSTOP`: how many
bytes does an `unsigned char` per page cost?) and these functions:

```c
void kref(void *pa);    // one more page table maps pa
int krefs(void *pa);    // how many page tables map pa
```

Then change the two existing ones:

- `kalloc` returns a page with counter 1;
- `kfree` decrements the counter and puts the page in the free list only
  when it reaches 0.

Careful with `kinit`: it calls `kfree` once for every page of RAM, when no
counter has been set yet.

Declare the new functions in `kernel/defs.h`. Nothing changes yet:
`cowtest` must still print 10 OK.

## Exercise 2: `fork` shares the pages

Rewrite the level-0 case of `copytree` in `kernel/vm.c`: instead of
`kalloc` + `memmove`, the child's PTE points to the same physical page,
and the page gets one more reference. If the page was writable, *both*
PTEs, the parent's and the child's, lose `PTE_W`.

Questions to answer before writing the code:

1. How will the page fault handler know that a read-only page is a shared
   page and not a page that is really read-only (the code)? Look at what
   the regions (`p->rg[]`) say. Why can we not use one of the RSW bits of
   the PTE (bits 8 and 9), as xv6 does? (§5.2)
2. `kfork` runs on the parent's page table, which is the active one. After
   taking `PTE_W` away from the parent's PTEs, what must `uvmcopy` do, and
   why? (Think about the TLB.)

Two exceptions: pages of the segment memory (`inarena`) are copied as today,
and so are the intermediate page tables (levels 2 and 1): only the pages
are shared, never the tables.

**What you will see** if you try now: every process that writes after a
`fork` is killed with a protection fault. The first is the shell, at the
first command, when it writes on its stack after forking the child:

```
[kernel] pid 2 (sh): write at 0x7ffffae0, sepc=...: region stack is rw- (protection fault) ...
```

and the system stops there. The region allows the write, the PTE does not:
this is exactly the case that the next exercise must handle.

## Exercise 3: the copy-on-write fault

In `fault()` (`kernel/vmspace.c`) the case "the page is there, but the
access is not allowed" today always ends in `F_PROT`. Add the
copy-on-write case: a write, allowed by the region, to a page that has no
`PTE_W`.

- If the page has more than one reference, the writer gets a copy: a new
  page, the content copied, the PTE pointing to it with `PTE_W`, one
  reference less on the old page.
- If the page has only one reference, the others have already copied it or
  have exited: there is nothing to copy, it is enough to give back `PTE_W`.

Add a new type `F_COW` (shown as `type=cow` in the `FAULT` events of the
trace), and make `vmfault` and `userfault` treat it as a success, like
`F_OK`. With `trace on`, a `cowtest` shows the copy-on-write faults one by
one.

Questions:

3. Why "one reference less" with `kfree`, and not a direct return of the
   old page to the free list?
4. Three processes share a page (a parent and two children). The parent
   writes, then the first child, then the second. How many copies are
   made? Who gets the original page?

**What you will see** if you try now: the shell prints `glass$` forever,
without waiting for a command. Before reading on, try to explain why: what
does `read()` do with the shell's buffer?

## Exercise 4: the kernel writes too

`copyout` (`kernel/vm.c`) writes into user memory on behalf of the system
calls: `read` into the buffer, `wait` into the status. It goes through the
page table with `userpage`, which today calls `vmfault` only for pages that
are not there. A copy-on-write page *is* there, but without `PTE_W`:
`userpage` refuses it, and the system call fails.

Make `userpage` call `vmfault` also when the kernel needs to write a page
that is there but read-only. `vmfault` decides, as for a write from user
mode: a copy-on-write page is copied, a page of the code stays refused.

**Check:** `cowtest: 12 OK, 0 FAIL`. Test 4 checks this exercise: `wait`
writes the status into a heap page shared with a child.

## Exercise 5: what it is worth

5. Run `cowtest bench` again and compare it with the value you wrote down.
   Where does the time go without copy-on-write?
6. `fork` is almost always followed by `exec` (§5 of block 1). How many
   pages does the shell copy now to run a command? Use `trace on` and
   count the `type=cow` faults of a `mem` launched from the shell.
7. Swap still copies the heap pages it manages (`swapdup`). What would it
   take to share them too? Think about a shared page that is sent to swap:
   whose PTEs must change?

## Going further

- `vmmap` could say how many pages of the process are shared: add a
  column, with `krefs`.
- **Zero pages**: with `vm lazy=1` each new heap page is allocated at the
  first access, even if it is only read. Linux maps a single page of zeros,
  read-only, and copies it at the first write (OSTEP §23.2, demand zeroing):
  with the copy-on-write it is a few lines.
- `vfork` (BSD) does not even copy the page table: the parent waits until
  the child calls `exec`. What can the child break?

## The solution

The solution is not in this repository: ask your instructor.
