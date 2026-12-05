# JahidOS

A small hobby operating system for 32-bit x86 PCs, written from scratch in C, with a little NASM assembly.

It boots with GRUB and drives the screen, keyboard, timer, clock and an IDE hard disk directly. It manages its
own memory with paging switched on, and runs several kernel threads at once with a preemptive scheduler.
User programs are separate ELF files on a FAT16 disk. Each one runs in ring 3 in its own address space and can
reach the kernel only through system calls. There is a kernel shell, a user-space shell (`sh`) with its own programs, an 800x600 graphics mode with a mouse and a small window system (`run desktop`), a network stack with TCP that can download web pages (`wget`), and a Snake game. It has no
libc and no outside code: about 10,000 lines in total. It starts every CPU of the machine and can spread work over them.

![JahidOS booting](docs/screenshots/boot.png)

## Features

- **Boot**: Multiboot 1 kernel loaded by GRUB, 32-bit protected mode, flat GDT
- **Interrupts**: IDT with all 32 CPU exceptions, 8259 PIC remapped to 32–47, `irq_install_handler()` API
- **Panic screen**: a red screen with all registers on any CPU exception. On a page fault it also shows the faulting address (CR2).
- **Drivers**
  - VGA text mode with colors, scrolling, a status bar with a live uptime clock, and a 500-line scrollback (Page Up / Page Down, or Shift + arrow keys)
  - PIT timer at 100 Hz
  - PS/2 keyboard (scancode set 1, Shift, Caps Lock, arrow keys, ring buffer)
  - PS/2 mouse (IRQ 12, 3-byte packets)
  - CMOS real-time clock
  - COM1 serial port for debug logs
  - IDE/ATA hard disk (PIO, LBA28)
  - PCI bus scan (`lspci`)
  - Intel e1000 network card (DMA descriptor rings, interrupts)
  - Bochs/QEMU graphics adapter: 800x600 in 32-bit color through a linear framebuffer, with shapes, the VGA font and a fixed-point Mandelbrot set (`gfx`), and a clean switch back to the text screen
- **Memory**
  - reads the BIOS memory map from GRUB
  - bitmap allocator for 4 KB page frames
  - `kmalloc` / `kfree` heap: first fit, merges free neighbours, grows when it runs out
  - a **higher-half kernel**: it runs at `0xC0000000`, where it also sees all of RAM, and that part is shared by every address space. The first 4 MB are never mapped, so a NULL pointer causes a page fault
  - **a separate address space for each process** (4 MB – 3 GB is private), so processes cannot see each other's memory
  - **demand paging**: `malloc` (on top of `sbrk`) and the stack get real memory only when a page is first touched; the stack grows by itself up to 1 MB
- **Multiple CPUs (SMP)**: finds the processors in the ACPI MADT, switches on their local APICs and starts them with INIT and STARTUP IPIs through a real-mode trampoline. The extra CPUs sleep in `hlt` until an IPI hands them a job. `smp` counts primes on one CPU and then on all four, about 2.6 times faster. The scheduler and the devices stay on CPU 0.
- **Multitasking**: preemptive round-robin scheduler on the timer. Kernel threads with their own stacks, sleep, blocking waits (the shell uses no CPU while it waits for a key), an idle task, stack overflow detection, and mutexes and semaphores (the screen and the disk are protected by locks).
- **User mode**: programs run in ring 3 with their own stacks and can reach the kernel only through `int 0x80` system calls: files (`open`, `read`, `write`, `close`, `readdir`, `mkdir`, `unlink`, `chdir` ...), the keyboard (`read` from fd 0), and processes (`spawn`, `wait`, `exit`). Programs get `argc`/`argv`. The kernel checks every pointer they pass. Kernel memory and privileged instructions are off limits: a program that touches them is killed, and the OS keeps running. Ctrl+C stops the foreground program; a killed process dies only when it returns to ring 3, so it never leaves a lock or a half-written file behind.
- **User-space shell**: `run sh` starts a shell that is itself a ring-3 program. It reads the keyboard through system calls and starts `/bin` programs (`ls`, `cat`, `echo` (with `> file`), `mkdir`, `rm`, `guess`, ...) with `spawn` + `wait`.
- **ELF loader**: every user program is its own ELF executable, linked at `0x40000000`. The loader checks every header field and copies each segment into the process's address space. Code pages are read-only and `.bss` is zeroed.
- **FAT16 filesystem** with subdirectories and long file names (VFAT): `ls`, `cd`, `mkdir`, `cat`, `write`, `cp`, `rm`, `df`, and `run` loads programs from `/bin`. The disk image is a normal FAT16 image, so Linux `mtools` can read the files JahidOS writes, and the other way round.
- **Network stack**: Ethernet, ARP, IPv4, ICMP, UDP, a DHCP client (gets its address, gateway and DNS server at boot) a DNS client and a TCP client (handshake, retransmission, receive window, FIN/RST). `ping example.com` really reaches the internet through QEMU's NAT, and user programs get sockets through system calls (`resolve`, `connect`, `send`, `recv`, `sclose`): `run wget example.com` fetches a web page over HTTP.
- **Graphics for user programs**: `gfx_open` switches to 800x600 and maps the video memory straight into the calling process, so a ring-3 program draws by writing pixels. `mouse` and `getkey` read the mouse and the keyboard without waiting. Exit, Ctrl+C or a crash switch back to the text screen, and text printed meanwhile is kept.
- **Desktop** (`run desktop`): a window system written as a user program. Windows can be dragged, raised, closed and reopened from a taskbar. It has a Paint program, Notes you can type into, a clock with a bouncing ball, and a mouse pointer. Every frame is drawn in a back buffer first, so nothing flickers.
- **Shell**: `jahidos>` prompt with Backspace editing, Up/Down history, and a command table
- **Snake**: steer with the arrow keys or WASD. Shows score and best score, speeds up as you eat, has pause and a game over screen.
- **Own small libc**: `memset`, `memcpy`, `strlen`, `strcmp`, `itoa`, and a `kprintf` with `%d %u %x %s %c %p`, widths and zero padding

## Screenshots

| Desktop with windows and a mouse (`run desktop`) | Four CPUs at work (`smp`) |
|---|---|
| ![desktop](docs/screenshots/phase21.png) | ![smp](docs/screenshots/phase22.png) |

| HTTP over TCP (`run wget`) | Network (`ifconfig`, `ping`, `host`) |
|---|---|
| ![wget](docs/screenshots/phase20.png) | ![network](docs/screenshots/phase19.png) |

| Graphics mode (`gfx`) | |
|---|---|
| ![gfx](docs/screenshots/phase18.png) | 800x600 in 32-bit color, drawn by the kernel through the Bochs/QEMU adapter's linear framebuffer. |

| Demand paging (`run vmtest`) | |
|---|---|
| ![vmtest](docs/screenshots/phase17.png) | Memory is real only once it is touched: `malloc(2 MB)` costs 4 KB until the program writes to it. A runaway recursion hits the 1 MB stack limit and only that program dies. |

| Shell | Memory manager |
|---|---|
| ![Shell](docs/screenshots/phase5.png) | ![mem and memtest](docs/screenshots/phase8.png) |

| Snake | Game over |
|---|---|
| ![Snake](docs/screenshots/phase7.png) | ![Game over](docs/screenshots/snake-gameover.png) |

| Directories and long names | User-space shell (`run sh`) |
|---|---|
| ![Filesystem](docs/screenshots/phase15.png) | ![sh](docs/screenshots/phase16.png) |

| User mode (`run hello`, `run evil`) | |
|---|---|
| ![User programs](docs/screenshots/phase10.png) | `hello` runs at privilege level 3. `evil` asks the kernel to print kernel memory and is refused. It then reads kernel memory directly and is killed by a page fault, while the OS keeps running. |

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
| `time` | date and time in Bangladesh (UTC+6), and the UTC time of the CMOS clock |
| `color <fg> <bg>` | change text colors, by name or number. With no arguments it shows the palette. |
| `mem` / `mem map` | total, used and free memory, heap and paging info / the BIOS memory map |
| `memtest` | self-test of the page frame allocator and `kmalloc`/`kfree` |
| `snake` | play Snake |
| `gfx` | switch to 800x600 graphics and draw a demo; any key goes back |
| `lspci` | list the devices on the PCI bus |
| `smp [limit]` | list the CPUs, then count primes on one CPU and on all of them |
| `ifconfig [ip mask gw]` / `dhcp` | show or set the network settings / ask DHCP again |
| `ping <host> [count]` | ping an address or a name (`ping example.com`) |
| `host <name>` / `arp` | DNS lookup / the ARP cache |
| `ls [dir]` / `df` | list a directory / disk and filesystem usage |
| `cd [dir]` / `pwd` / `mkdir <dir>` | change, show, make directories (the prompt shows where you are) |
| `cat <file>` | show a file. Names with spaces go in quotes: `cat "my notes.txt"` |
| `write <file> <text>` | create or replace a file with the text |
| `cp <from> <to>` / `rm <path>` | copy a file (into a directory too) / delete a file or an empty directory |
| `run <program> [args] [&]` | load `/bin/<program>.elf` and run it in ring 3 (`./x` or `/dir/x.elf` runs any file). `&` runs it in the background, and Ctrl+C stops a foreground program. Try `run sh` for the user shell. Programs: `sh`, `ls`, `cat`, `echo`, `mkdir`, `rm`, `guess`, `wget`, `desktop`, `vmtest`, `hello`, `count`, `busy`, `secret`, `evil`, `hack`, `files`, `fstest` |
| `help [command]` | all commands, or how to use one |
| `ps` | list tasks with ring, state and CPU usage |
| `spawn <spinner\|counter\|primes>` | start a demo task that draws in the status bar |
| `synctest` | a race condition without a lock, the same with a mutex, and a producer/consumer with semaphores |
| `kill <id>` | stop a task |
| `about` / `logo` | about JahidOS / the big JahidOS logo |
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
make            # builds the kernel, the user programs (ELF), jahidos.iso and disk.img
make run        # boots it in QEMU with 4 CPUs, the hard disk and a network card; the serial log appears in your terminal
```

Other targets:

```bash
make debug                               # QEMU paused + gdb attached on :1234
make cleandisk                           # delete disk.img (your files!); the next make creates a new one
mdir -i disk.img ::                      # look at the JahidOS disk from Linux (mtools)
make clean && make run TEST=DIVZERO      # kernel that crashes on purpose (also TEST=UD2)
addr2line -e build/jahidos.bin 0x00102FC9   # turn a crash EIP into file:line
```

Headless test (no window). It types commands with QEMU's `sendkey`, saves screenshots, and prints the serial log:

```bash
python3 tools/qemu_test.py jahidos.iso /tmp/out wait:3 'type:help\n' wait:1 text:help shot:help
```

`disk.img` is only created when it is missing, so the files you write in JahidOS survive rebuilds. Every
`make` copies the newest programs onto it. The test tool attaches it as a snapshot, so tests never change it.

The Makefile uses the host `gcc -m32`. If an `i686-elf-gcc` cross compiler is on your `PATH`, it uses that instead.

## Project structure

```
jahidos/
├── boot/            boot.asm (Multiboot header, stack, entry), linker.ld
├── arch/i386/       gdt.c, idt.c, isr.c, pic.c, irq.c, paging.c, reboot.c, acpi.c, lapic.c, smp.c
│                    tss.c, ap_boot.asm (CPU start-up), gdt_flush.asm, isr_stubs.asm, irq_stubs.asm, switch.asm, usermode.asm
├── kernel/          kernel.c (kernel_main: start everything in order), panic.c, task.c (scheduler),
│                    sync.c (mutex, semaphore), syscall.c (int 0x80), process.c (processes),
│                    file.c (open files), elf.c (ELF loader), modules.c, ugfx.c (screen for programs)
├── drivers/         vga.c, serial.c, timer.c, keyboard.c, mouse.c, rtc.c, ata.c (hard disk),
│                    pci.c, gfx.c (graphics mode), e1000.c (network card)
├── net/             net.c (Ethernet, network task), arp.c, ipv4.c (IP + ICMP), udp.c, dhcp.c, dns.c, tcp.c
├── mm/              pmm.c (page frames), heap.c (kmalloc/kfree)
├── fs/              fat.c (FAT16: directories, long names), path.c (clean absolute paths)
├── lib/             string.c, kprintf.c
├── shell/           shell.c (line editing, history, parser), commands.c (command table), fs_commands.c
├── user/            user programs, each its own ELF: ulib.c (_start, system calls), user.ld,
│                    sh.c (user shell), ls.c, cat.c, echo.c, mkdir.c, rm.c, guess.c, wget.c, desktop.c, vmtest.c,
│                    hello.c, count.c, busy.c, secret.c, evil.c, hack.c, files.c, fstest.c
├── apps/            snake.c, demos.c (demo tasks), synctest.c, gfxdemo.c, smpdemo.c
├── include/         one header per module, same folders as the sources
├── tools/           qemu_test.py (headless test driver)
└── docs/screenshots/
```

## How it works

1. **Boot.** GRUB finds the Multiboot header in `boot/boot.asm` and loads the kernel at 1 MB. It then jumps to `_start`, which sets up a 16 KB stack and calls `kernel_main()`.
2. **Segments and interrupts.** `gdt.c` installs a flat 4 GB code and data segment. `idt.c` fills the interrupt table. Exceptions 0–31 go to `isr.c`, which shows the panic screen. The PIC is remapped so that hardware IRQs 0–15 arrive as interrupts 32–47, and `irq.c` passes each one to the driver that registered for it, then sends the End Of Interrupt (EOI).
3. **Timer and keyboard.** The PIT raises IRQ 0 100 times a second. That counter drives uptime, `timer_sleep_ms()` and the speed of Snake. The keyboard raises IRQ 1 for every press and release. The driver turns scancodes into characters and stores them in a ring buffer, which `kbd_getchar()` and `kbd_poll()` read from.
4. **Memory.** `pmm.c` builds a bitmap with one bit per 4 KB frame from GRUB's memory map. The first 1 MB and the kernel image are marked as used. `boot.asm` switches paging on with 4 MB pages and jumps to the kernel's real address at `0xC0100000`. Then `paging.c` maps all of RAM at `0xC0000000 + physical address`, so the kernel can reach any frame. Finally `heap.c` takes frames from the PMM and splits them into `kmalloc` blocks.
5. **Tasks.** Every task has its own stack. `switch_context` (a few lines of assembly) saves the registers of the old task on its stack, switches the stack pointer, and pops the new task's registers. The timer calls the scheduler every tick. After 2 ticks it switches to the next ready task in the list (round robin). Tasks that sleep or wait for a key are skipped until they are woken. When nobody can run, the idle task halts the CPU.
6. **Processes.** A process gets its own page directory. The kernel part (from 3 GB up) points to the same shared kernel page tables, and the rest (4 MB – 3 GB) is private. A page fault on an untouched heap or stack page is not an error: the kernel maps a fresh page and the program continues. The scheduler loads the process's directory into CR3 when it switches to it. As a result, `secret` can run three times at once with the same variable address, and each copy still keeps its own value.
7. **Programs.** `run hello` reads `/bin/hello.elf` from the FAT16 disk (`ata.c` reads sectors; `fat.c` walks the path directory by directory and follows the file's cluster chain). It then hands the file to `elf.c`, which maps and fills the program's segments. Without a disk, the same ELF files come from GRUB, which loads them as Multiboot modules. `usermode.asm` builds the stack frame `iret` expects and "returns" into ring 3 at the ELF entry point.
8. **System calls.** A program reaches the kernel only through `int 0x80`. The kernel checks every pointer it receives against the process's page tables before using it. An interrupt that arrives in ring 3 switches to the task's kernel stack, which the scheduler records in the TSS. A fault in ring 3 kills only that process. Programs use files through `open`/`read`/`write`/`close`: `open` loads the whole file into a kernel buffer, and `close` (or `exit`) writes it back.
9. **Shell.** `shell.c` reads a line with editing and history and splits it into `argv`. It then looks the command up in the table in `commands.c`. To add a command, write one function and add one line to the table. To add a user program, drop `user/<name>.c` with a `main()` into the folder: the Makefile builds it and copies it onto the disk.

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
- [x] Phase 10: user mode (ring 3), system calls, process isolation from the kernel
- [x] Phase 11: a page directory per process, so processes are isolated from each other too
- [x] Phase 12: ELF loader, so user programs are separate executables
- [x] Phase 13: ATA disk driver and a FAT16 filesystem, with programs loaded from the disk
- [x] Phase 14: mutexes and semaphores; the screen and the filesystem are task-safe
- [x] Phase 15: subdirectories, long file names, and file system calls for user programs
- [x] Phase 16: keyboard input for user programs, Ctrl+C, `spawn`/`wait`, and a user-space shell
- [x] Phase 17: higher-half kernel, demand paging, `sbrk` and `malloc`
- [x] Phase 18: graphics mode with a linear framebuffer (Bochs/QEMU adapter found over PCI)
- [x] Phase 19: network stack: e1000 driver, ARP, IPv4, ICMP (`ping`), UDP, DHCP, DNS
- [x] Phase 20: TCP, socket system calls, and `wget` (an HTTP client)
- [x] Phase 21: graphics for user programs, a PS/2 mouse driver, and a desktop with windows
- [x] Phase 22: multiple CPUs: ACPI, local APIC, AP start-up, parallel jobs (`smp`)
- [x] Phase 23: scrollback with Page Up / Page Down, and a `logo` command

## Author

**Md Jahidul Kamal Islam** ([@jahidulnishat](https://github.com/jahidulnishat))

Built as a learning project to understand how an operating system works, from the first instruction up.
