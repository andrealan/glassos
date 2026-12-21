#ifndef GLASSOS_ELF_H
#define GLASSOS_ELF_H
#include "types.h"

#define ELF_MAGIC 0x464C457FU   // "\x7FELF" little endian
#define PT_LOAD 1
#define PF_X 1
#define PF_W 2
#define PF_R 4

typedef struct {
  uint magic;
  uint8 elf[12];
  unsigned short type, machine;
  uint version;
  uint64 entry, phoff, shoff;
  uint flags;
  unsigned short ehsize, phentsize, phnum, shentsize, shnum, shstrndx;
} Elf64_Ehdr;

typedef struct {
  uint type, flags;
  uint64 off, vaddr, paddr, filesz, memsz, align;
} Elf64_Phdr;
#endif
