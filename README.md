# JahidOS

A small hobby operating system for 32-bit x86 PCs, written from scratch in C, with a little NASM assembly.

It boots with GRUB, drives the screen, keyboard, timer and clock directly, manages its own memory with
paging switched on, runs several kernel threads at once with a preemptive scheduler, and gives you a shell
with a handful of commands and a Snake game. It has no libc and
no outside code: about 2,800 lines in total.

![JahidOS booting](docs/screenshots/boot.png)

## Features

- **Boot**: Multiboot 1 kernel loaded by GRUB, 32-bit protected mode, flat GDT
- **Interrupts**: IDT with all 32 CPU exceptions, 8259 PIC remapped to 32–47, `irq_install_handler()` API
- **Panic screen**: a red screen with all registers on any CPU exception. On a page fault it also shows the faulting address (CR2).
- **Drivers**
  - VGA text mode with colors, scrolling, and a status bar with a live uptime clock
  - PIT timer at 100 Hz
  - PS/2 keyboard (scancode set 1, Shift, Caps Lock, arrow keys, ring buffer)
  - CMOS real-time clock
  - COM1 serial port for debug logs
- **Memory**
  - reads the BIOS memory map from GRUB
  - bitmap allocator for 4 KB page frames
  - `kmalloc` / `kfree` heap: first fit, merges free neighbours, grows when it runs out
  - paging with an identity map. Page 0 is left unmapped, so a NULL pointer causes a page fault.
- **Multitasking**: preemptive round-robin scheduler on the timer. Kernel threads with their own stacks, sleep, blocking waits (the shell uses no CPU while it waits for a key), an idle task, and stack overflow detection.
- **Shell**: `jahidos>` prompt with Backspace editing, Up/Down history, and a command table
- **Snake**: steer with the arrow keys or WASD. Shows score and best score, speeds up as you eat, has pause and a game over screen.
- **Own small libc**: `memset`, `memcpy`, `strlen`, `strcmp`, `itoa`, and a `kprintf` with `%d %u %x %s %c %p`, widths and zero padding

## Screenshots

| Shell | Memory manager |
|---|---|
| ![Shell](docs/screenshots/phase5.png) | ![mem and memtest](docs/screenshots/phase8.png) |

| Snake | Game over |
|---|---|
| ![Snake](docs/screenshots/phase7.png) | ![Game over](docs/screenshots/snake-gameover.png) |

| Multitasking (`spawn`, `ps`) | |
|---|---|
| ![Tasks in the status bar](docs/screenshots/phase9.png) | Three tasks run at once: `primes` never gives up the CPU, but the timer still switches away from it, so the shell stays responsive. |

| Keyboard and uptime clock | Kernel panic (NULL pointer) |
|---|---|
| ![Keyboard echo](docs/screenshots/phase4.png) | ![Page fault panic](docs/screenshots/panic-pagefault.png) |

## Shell commands

| Command | What it does |
|---|---|
| `help` | list all commands |
| `clear` | clear the screen |
| `echo <text>` | print the text back |
| `uptime` | time since boot |
| `time` | date and time from the CMOS clock (UTC in QEMU) |
| `color <fg> <bg>` | change text colors, by name or number. With no arguments it shows the palette. |
| `mem` / `mem map` | total, used and free memory, heap and paging info / the BIOS memory map |
| `memtest` | self-test of the page frame allocator and `kmalloc`/`kfree` |
| `snake` | play Snake |
| `ps` | list tasks with state and CPU usage |
| `spawn <spinner\|counter\|primes>` | start a demo task that draws in the status bar |
| `kill <id>` | stop a task |
| `about` | about JahidOS |
| `panic [ud2\|pf]` | crash on purpose: divide by zero, invalid opcode, or NULL page fault |
| `reboot` | restart the machine |

## Build and run (WSL2 / Ubuntu)

Install the tools:

```bash
sudo apt update
sudo apt install -y build-essential nasm grub-pc-bin grub-common xorriso mtools qemu-system-x86 gdb
```

Build and run:

```bash
git clone https://github.com/jahidulnishat/jahidos.git
cd jahidos
make            # builds build/jahidos.bin and jahidos.iso
make run        # boots it in QEMU; the serial debug log appears in your terminal
```

Other targets:

```bash
make debug                               # QEMU paused + gdb attached on :1234
make clean && make run TEST=DIVZERO      # kernel that crashes on purpose (also TEST=UD2)
addr2line -e build/jahidos.bin 0x00102FC9   # turn a crash EIP into file:line
```

Headless test (no window). It types commands with QEMU's `sendkey`, saves screenshots, and prints the serial log:

```bash
python3 tools/qemu_test.py jahidos.iso /tmp/out wait:3 'type:help\n' wait:1 text:help shot:help
```

The Makefile uses the host `gcc -m32`. If an `i686-elf-gcc` cross compiler is on your `PATH`, it uses that instead.

## Project structure

```
jahidos/
├── boot/            boot.asm (Multiboot header, stack, entry), linker.ld
├── arch/i386/       gdt.c, idt.c, isr.c, pic.c, irq.c, paging.c, reboot.c
│                    gdt_flush.asm, isr_stubs.asm, irq_stubs.asm, switch.asm
├── kernel/          kernel.c (kernel_main: start everything in order), panic.c, task.c (scheduler)
├── drivers/         vga.c, serial.c, timer.c, keyboard.c, rtc.c
├── mm/              pmm.c (page frames), heap.c (kmalloc/kfree)
├── lib/             string.c, kprintf.c
├── shell/           shell.c (line editing, history, parser), commands.c (command table)
├── apps/            snake.c, demos.c (demo tasks)
├── include/         one header per module, same folders as the sources
├── iso/boot/grub/   grub.cfg
├── tools/           qemu_test.py (headless test driver)
└── docs/screenshots/
```

## How it works

1. **Boot.** GRUB finds the Multiboot header in `boot/boot.asm` and loads the kernel at 1 MB. It then jumps to `_start`, which sets up a 16 KB stack and calls `kernel_main()`.
2. **Segments and interrupts.** `gdt.c` installs a flat 4 GB code and data segment. `idt.c` fills the interrupt table. Exceptions 0–31 go to `isr.c`, which shows the panic screen. The PIC is remapped so that hardware IRQs 0–15 arrive as interrupts 32–47, and `irq.c` passes each one to the driver that registered for it, then sends the End Of Interrupt (EOI).
3. **Timer and keyboard.** The PIT raises IRQ 0 100 times a second. That counter drives uptime, `timer_sleep_ms()` and the speed of Snake. The keyboard raises IRQ 1 for every press and release. The driver turns scancodes into characters and stores them in a ring buffer, which `kbd_getchar()` and `kbd_poll()` read from.
4. **Memory.** `pmm.c` builds a bitmap with one bit per 4 KB frame from GRUB's memory map. The first 1 MB and the kernel image are marked as used. `paging.c` then identity-maps all RAM (virtual address = physical address) and leaves page 0 unmapped. Finally `heap.c` takes frames from the PMM and splits them into `kmalloc` blocks.
5. **Tasks.** Every task has its own stack. `switch_context` (a few lines of assembly) saves the registers of the old task on its stack, switches the stack pointer, and pops the new task's registers. The timer calls the scheduler every tick. After 2 ticks it switches to the next ready task in the list (round robin). Tasks that sleep or wait for a key are skipped until they are woken. When nobody can run, the idle task halts the CPU.
6. **Shell.** `shell.c` reads a line with editing and history and splits it into `argv`. It then looks the command up in the table in `commands.c`. To add a command, write one function and add one line to the table.

## Roadmap

- [x] Phase 1: GRUB boot, VGA text driver
- [x] Phase 2: serial debug log, GDT
- [x] Phase 3: IDT, exception handlers, panic screen
- [x] Phase 4: PIC, IRQs, PIT timer, PS/2 keyboard
- [x] Phase 5: interactive shell
- [x] Phase 6: memory map, page frame allocator, kernel heap
- [x] Phase 7: Snake
- [x] Phase 8: RTC clock, paging
- [x] Phase 9: preemptive multitasking (kernel threads, round-robin scheduler)
- [ ] Higher-half kernel and a virtual memory manager (map and unmap pages on demand)
- [ ] Mutexes / semaphores, and a task-safe screen so background tasks can print
- [ ] User mode (ring 3) and system calls
- [ ] A simple filesystem (initrd or FAT12) and an ATA disk driver
- [ ] VESA framebuffer graphics

## Author

**Md Jahidul Kamal Islam** ([@jahidulnishat](https://github.com/jahidulnishat))

Built as a learning project to understand how an operating system works, from the first instruction up.
