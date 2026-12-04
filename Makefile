# Makefile - build JahidOS
#
#   kernel:        every .c / .asm in the kernel folders -> build/jahidos.bin
#   user programs: user/<name>.c + user/ulib.c -> build/programs/<name>.elf
#   ISO:           build/iso/ (kernel + programs + generated grub.cfg) -> jahidos.iso
# GRUB loads each program as a Multiboot module; the kernel's ELF loader runs it.

# Use a cross-compiler if you have one, otherwise host gcc in 32-bit mode.
CC := $(shell command -v i686-elf-gcc 2>/dev/null || echo gcc)
LD := $(shell command -v i686-elf-ld 2>/dev/null || echo ld)

KERNEL_DIRS := boot arch kernel drivers mm lib shell apps
CFLAGS   := -m32 -std=gnu99 -ffreestanding -O2 -g -Wall -Wextra \
            -fno-pie -fno-stack-protector -fno-builtin -nostdlib \
            -fno-tree-loop-distribute-patterns \
            -Iinclude -MMD -MP
LDFLAGS  := -m elf_i386 -T boot/linker.ld -nostdlib
USER_LDFLAGS := -m elf_i386 -T user/user.ld -nostdlib -z max-page-size=4096

# make run TEST=DIVZERO  -> builds a kernel that crashes on purpose
ifdef TEST
CFLAGS += -DTEST_$(TEST)
endif

C_SRCS   := $(shell find $(KERNEL_DIRS) -name '*.c' 2>/dev/null)
ASM_SRCS := $(shell find $(KERNEL_DIRS) -name '*.asm' 2>/dev/null)
OBJS     := $(patsubst %,build/%.o,$(ASM_SRCS) $(C_SRCS))

PROGRAMS := $(basename $(notdir $(filter-out user/ulib.c,$(wildcard user/*.c))))
ELFS     := $(patsubst %,build/programs/%.elf,$(PROGRAMS))
DEPS     := $(OBJS:.o=.d) build/user/ulib.c.d $(patsubst %,build/user/%.c.d,$(PROGRAMS))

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

build/programs/%.elf: build/user/%.c.o build/user/ulib.c.o user/user.ld
	@mkdir -p $(dir $@)
	@echo "  LD    $@"
	@$(LD) $(USER_LDFLAGS) -o $@ $< build/user/ulib.c.o

$(ISO): $(KERNEL) $(ELFS)
	@rm -rf build/iso && mkdir -p build/iso/boot/grub build/iso/boot/programs
	@cp $(KERNEL) build/iso/boot/jahidos.bin
	@cp $(ELFS) build/iso/boot/programs/
	@{ echo 'set timeout=0'; echo 'set default=0'; echo 'menuentry "JahidOS" {'; \
	   echo '    multiboot /boot/jahidos.bin'; \
	   for p in $(PROGRAMS); do echo "    module /boot/programs/$$p.elf $$p"; done; \
	   echo '    boot'; echo '}'; } > build/iso/boot/grub/grub.cfg
	@echo "  ISO   $@  (programs: $(PROGRAMS))"
	@grub-mkrescue -o $@ build/iso 2>/dev/null

run: $(ISO)
	$(QEMU) -cdrom $< -serial stdio

debug: $(ISO)
	$(QEMU) -cdrom $< -s -S &
	gdb $(KERNEL) -ex "target remote :1234"

clean:
	rm -rf build $(ISO)

.PHONY: all run debug clean
.SECONDARY:
-include $(DEPS)
