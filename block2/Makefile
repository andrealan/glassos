# GlassOS: make           build
#          make qemu      start the interactive shell (exit with Ctrl-A x, or "halt")
#          make demo D=demos/fifo-sjf.txt   run a demo and draw the Gantt chart
#          make qemu-gdb  start QEMU waiting for gdb on port 1234

# Compiler prefix: Linux packages use riscv64-unknown-elf-, Homebrew uses
# riscv64-elf-. Detected automatically; override with make TOOLPREFIX=...
ifndef TOOLPREFIX
TOOLPREFIX := $(shell if command -v riscv64-unknown-elf-gcc >/dev/null 2>&1; then echo riscv64-unknown-elf-; \
                elif command -v riscv64-elf-gcc >/dev/null 2>&1; then echo riscv64-elf-; \
                else echo riscv64-unknown-elf-; fi)
endif
CC      = $(TOOLPREFIX)gcc
OBJDUMP = $(TOOLPREFIX)objdump
QEMU   ?= qemu-system-riscv64

CFLAGS  = -Wall -O2 -g -march=rv64imac_zicsr_zifencei -mabi=lp64 -mcmodel=medany \
          -mno-relax -ffreestanding -fno-common -nostdlib -fno-builtin \
          -fno-stack-protector -fno-pie -fno-omit-frame-pointer \
          -fno-asynchronous-unwind-tables -fno-unwind-tables
LDFLAGS = -nostdlib -no-pie -Wl,--no-warn-rwx-segments -Wl,-z,max-page-size=4096

B = build
UPROGS = init sh job iojob cpu forkdemo systest mem fault stack heap refs wset tlb seginfo hold falloc repltest cowtest buddytest

KSRC = $(wildcard kernel/*.c) lib/format.c
KASM = $(wildcard kernel/*.S)
KOBJ = $(patsubst %.c,$(B)/%.o,$(KSRC)) $(patsubst %.S,$(B)/%.o,$(KASM)) $(B)/userprogs.o
ULIB = $(B)/user/start.o $(B)/user/usys.o $(B)/user/ulib.o $(B)/user/umalloc.o $(B)/lib/format.o
UBIN = $(addprefix $(B)/user/,$(UPROGS))
HDRS = $(wildcard kernel/*.h include/*.h lib/*.h user/*.h)

QEMUOPTS = -machine virt -bios default -m 128M -smp 1 -nographic -kernel $(B)/kernel.elf

all: $(B)/kernel.elf

$(B)/%.o: %.c $(HDRS)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c -o $@ $<

$(B)/%.o: %.S $(HDRS)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c -o $@ $<

$(B)/user/%: $(B)/user/%.o $(ULIB) user/user.ld
	$(CC) $(CFLAGS) $(LDFLAGS) -T user/user.ld -o $@ $(ULIB) $<

# buddytest also links the buddy allocator of the lab (docs/lab-buddy.md).
$(B)/user/buddytest: $(B)/user/buddytest.o $(B)/user/buddy.o $(ULIB) user/user.ld
	$(CC) $(CFLAGS) $(LDFLAGS) -T user/user.ld -o $@ $(ULIB) $(B)/user/buddytest.o $(B)/user/buddy.o

# User programs are embedded in the kernel (there is no file system yet).
$(B)/userprogs.S: $(UBIN)
	@{ echo '.section .rodata'; \
	  for p in $(UPROGS); do \
	    echo ".align 3"; \
	    echo "_prog_$${p}: .incbin \"$(B)/user/$$p\""; \
	    echo "_prog_$${p}_end:"; \
	    echo "_name_$${p}: .string \"$$p\""; \
	  done; \
	  echo '.align 3'; echo '.globl progtab'; echo 'progtab:'; \
	  for p in $(UPROGS); do echo ".dword _name_$${p}, _prog_$${p}, _prog_$${p}_end"; done; \
	  echo '.dword 0, 0, 0'; } > $@

$(B)/userprogs.o: $(B)/userprogs.S
	$(CC) $(CFLAGS) -c -o $@ $<

$(B)/kernel.elf: $(KOBJ) kernel/kernel.ld
	$(CC) $(CFLAGS) $(LDFLAGS) -T kernel/kernel.ld -o $@ $(KOBJ)
	$(OBJDUMP) -S $@ > $(B)/kernel.asm

qemu: $(B)/kernel.elf
	$(QEMU) $(QEMUOPTS)

qemu-gdb: $(B)/kernel.elf
	@echo "in another terminal: gdb-multiarch $(B)/kernel.elf -ex 'target remote :1234'"
	$(QEMU) $(QEMUOPTS) -S -gdb tcp::1234

demo: $(B)/kernel.elf
	tools/run.sh $(D)

clean:
	rm -rf build out

.PHONY: all qemu qemu-gdb demo clean
.SECONDARY:
