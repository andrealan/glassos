// A buddy allocator (OSTEP ch. 17.4): the lab docs/lab-buddy.md.
// It manages an arena of 64 KB, split into blocks of 2^k bytes.
#ifndef GLASSOS_BUDDY_H
#define GLASSOS_BUDDY_H

#define BMINORDER 5    // the smallest block: 2^5 = 32 bytes
#define BMAXORDER 16   // the whole arena: 2^16 = 64 KB

void binit(void *mem);            // mem: 64 KB, at first a single free block
void *balloc(unsigned long n);    // a block of 2^k >= n bytes; 0 if there is none
void bfree(void *p);              // p: a block returned by balloc
int border(void *p);              // order k of the allocated block p, -1 if p is not one
int bfreecount(int k);            // how many free blocks of order k
long boffset(void *p);            // offset of p from the start of the arena
void bdump(void);                 // prints the blocks of the arena and the free lists

#endif
