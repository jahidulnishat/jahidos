# Makefile - build JahidOS
# Finds every .c and .asm file in the source folders, builds each into
# build/<same path>.o, links them into build/jahidos.bin and wraps that
# in a bootable GRUB ISO.

# Use a cross-compiler if you have one, otherwise host gcc in 32-bit mode.
CC := $(shell command -v i686-elf-gcc 2>/dev/null || echo gcc)
LD := $(shell command -v i686-elf-ld 2>/dev/null || echo ld)

SRC_DIRS := boot arch kernel drivers mm lib shell apps user
CFLAGS   := -m32 -std=gnu99 -ffreestanding -O2 -g -Wall -Wextra \
            -fno-pie -fno-stack-protector -fno-builtin -nostdlib \
            -fno-tree-loop-distribute-patterns \
            -Iinclude -MMD -MP
# --no-warn-rwx-segments: the .user section holds user code AND data on purpose
# (no page is read-only yet), so one load segment is read+write+execute.
LDFLAGS  := -m elf_i386 -T boot/linker.ld -nostdlib --no-warn-rwx-segments

# make run TEST=DIVZERO  -> builds a kernel that crashes on purpose
ifdef TEST
CFLAGS += -DTEST_$(TEST)
endif

C_SRCS   := $(shell find $(SRC_DIRS) -name '*.c' 2>/dev/null)
ASM_SRCS := $(shell find $(SRC_DIRS) -name '*.asm' 2>/dev/null)
OBJS     := $(patsubst %,build/%.o,$(ASM_SRCS) $(C_SRCS))
DEPS     := $(OBJS:.o=.d)

KERNEL := build/jahidos.bin
ISO    := jahidos.iso
QEMU   := qemu-system-i386 -m 128

all: $(ISO)

build/%.c.o: %.c
	@mkdir -p $(dir $@)
	@echo "  CC    $<"
	@$(CC) $(CFLAGS) -c $< -o $@

build/%.asm.o: %.asm
	@mkdir -p $(dir $@)
	@echo "  AS    $<"
	@nasm -f elf32 $< -o $@

$(KERNEL): $(OBJS) boot/linker.ld
	@echo "  LD    $@"
	@$(LD) $(LDFLAGS) -o $@ $(OBJS)
	@grub-file --is-x86-multiboot $@ && echo "  OK    Multiboot header found"

$(ISO): $(KERNEL) iso/boot/grub/grub.cfg
	@cp $< iso/boot/jahidos.bin
	@echo "  ISO   $@"
	@grub-mkrescue -o $@ iso 2>/dev/null

run: $(ISO)
	$(QEMU) -cdrom $< -serial stdio

debug: $(ISO)
	$(QEMU) -cdrom $< -s -S &
	gdb $(KERNEL) -ex "target remote :1234"

clean:
	rm -rf build iso/boot/jahidos.bin $(ISO)

.PHONY: all run debug clean
-include $(DEPS)
