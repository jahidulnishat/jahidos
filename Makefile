# Makefile - build JahidOS
# Uses i686-elf-gcc if you built a cross-compiler, otherwise host gcc in 32-bit mode.
CC := $(shell command -v i686-elf-gcc 2>/dev/null || echo gcc)
LD := $(shell command -v i686-elf-ld 2>/dev/null || echo ld)

CFLAGS  := -m32 -std=gnu99 -ffreestanding -O2 -g -Wall -Wextra \
           -fno-pie -fno-stack-protector -fno-builtin -nostdlib
LDFLAGS := -m elf_i386 -T linker.ld -nostdlib

ASM_SRCS := $(wildcard boot/*.asm)
C_SRCS   := $(wildcard kernel/*.c)
# make run TEST=DIVZERO  -> builds a kernel that crashes on purpose
ifdef TEST
CFLAGS += -DTEST_$(TEST)
endif

OBJS     := $(patsubst boot/%.asm,build/%.asm.o,$(ASM_SRCS)) \
            $(patsubst kernel/%.c,build/%.o,$(C_SRCS))

all: jahidos.iso

build/%.asm.o: boot/%.asm
	@mkdir -p build
	nasm -f elf32 $< -o $@

build/%.o: kernel/%.c kernel/*.h
	@mkdir -p build
	$(CC) $(CFLAGS) -c $< -o $@

build/jahidos.bin: $(OBJS) linker.ld
	$(LD) $(LDFLAGS) -o $@ $(OBJS)
	grub-file --is-x86-multiboot $@ && echo "Multiboot OK"

jahidos.iso: build/jahidos.bin iso/boot/grub/grub.cfg
	cp $< iso/boot/jahidos.bin
	grub-mkrescue -o $@ iso 2>/dev/null

run: jahidos.iso
	qemu-system-i386 -cdrom $< -serial stdio

debug: jahidos.iso
	qemu-system-i386 -cdrom $< -s -S &
	gdb build/jahidos.bin -ex "target remote :1234"

clean:
	rm -rf build iso/boot/jahidos.bin jahidos.iso

.PHONY: all run debug clean
