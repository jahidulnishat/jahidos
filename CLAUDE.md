# CLAUDE.md — JahidOS

Hobby 32-bit x86 operating system in C (gnu99, freestanding). Boots with GRUB (Multiboot 1), runs in QEMU.
Author: Md Jahidul Kamal Islam (GitHub: jahidulnishat).

## Environment
- Windows 11 + WSL2 Ubuntu, Linux user `jahid`, project at `/home/jahid/jahidos`, edited in VS Code (WSL).
- Toolchain: host `gcc -m32 -ffreestanding`, `ld -m elf_i386`, `nasm -f elf32`, `grub-mkrescue` (+ xorriso, mtools),
  `qemu-system-i386`, `gdb`. A cross-compiler (`i686-elf-gcc`) is used automatically if it is on PATH.
- No sudo password available to the agent: packages must be installed by the user.

## Commands
| Command | What it does |
|---|---|
| `make` | build `build/jahidos.bin` and `jahidos.iso` |
| `make run` | boot in QEMU, serial log printed to the terminal |
| `make debug` | boot paused, attach gdb on :1234 |
| `make clean` | remove build outputs |
| `make clean && make run TEST=DIVZERO` (or `TEST=UD2`) | deliberate crash, must show the red panic screen |
| `python3 tools/qemu_test.py jahidos.iso OUT steps...` | headless boot test: sendkey typing, VGA text dump, PNG screenshot, serial log |
| `addr2line -e build/jahidos.bin <EIP>` | map a crash address to a source line |
| `qemu-system-i386 -cdrom jahidos.iso -d int,cpu_reset -no-reboot` | trace interrupts / triple faults |

Headless test example:
`python3 tools/qemu_test.py jahidos.iso /tmp/t wait:3 'type:help\n' wait:1 text:help shot:help`

## Layout
```
boot/          boot.asm (Multiboot entry, stack), linker.ld
arch/i386/     gdt.c gdt_flush.asm idt.c isr.c isr_stubs.asm pic.c irq.c irq_stubs.asm reboot.c paging.c tss.c switch.asm usermode.asm
kernel/        kernel.c (kernel_main: init in order, then shell), panic.c, task.c (scheduler),
               syscall.c (int 0x80), process.c (user programs)
drivers/       vga.c serial.c timer.c keyboard.c rtc.c
mm/            pmm.c (page frames) heap.c (kmalloc/kfree)
lib/           string.c kprintf.c
shell/         shell.c (line editing, history, parser) commands.c (command table)
user/          ring-3 programs: ulib.c (syscall wrappers, print) hello.c count.c busy.c secret.c evil.c hack.c
apps/          snake.c (Snake game, `snake` command), demos.c (demo tasks for `spawn`)
include/       one header per module, mirroring the folders (include/arch/io.h etc.)
iso/boot/grub/ grub.cfg
tools/         qemu_test.py (headless test driver)
docs/screenshots/  PNGs for the README
```

## Conventions
- C only (gnu99, freestanding, no libc). Allowed headers: stdint.h, stddef.h, stdbool.h, stdarg.h.
  Use our own `lib/string.c` (memset, memcpy, strlen, strcmp, strncmp, itoa, atoi) and `lib/kprintf.c`
  (`kprintf` screen, `klog` serial, `ksnprintf` buffer; %d %i %u %x %X %s %c %p, width and 0-pad).
- Assembly (NASM) only where C cannot: boot entry, segment/descriptor loading, interrupt stubs.
  Every .asm ends with `section .note.GNU-stack noalloc noexec nowrite progbits`.
- One module = one `.c` in its folder + one `.h` in `include/<folder>/`. Include as `"drivers/vga.h"`.
- Small, readable, commented code. `make clean && make` must have zero warnings.
- Makefile finds sources recursively; objects go to `build/<path>.o`, deps via `-MMD -MP`.
- Version string lives in `include/kernel/version.h`.
- Every phase: build clean, headless boot test (+ sendkey for input features), DIVZERO panic still works,
  update Status below, save `docs/screenshots/phaseN.png`, commit `Phase N: <summary>`.

## Design notes
- Screen row 0 is a status bar (title left, uptime clock right, redrawn by the timer IRQ once per second).
  Normal text scrolls in rows 1-24. The panic screen turns the bar off (and does `cli` first).
- IRQ handlers are registered with `irq_install_handler(n, fn)`; `irq_handler()` sends the EOI after `fn`.
- Keyboard: ring buffer filled by IRQ 1. `kbd_getchar()` blocks (hlt), `kbd_poll()` returns -1 if empty.
  Arrow keys come out as KEY_UP/DOWN/LEFT/RIGHT (0x80-0x83).
- Shell: add a command = write `cmd_xxx(argc, argv)` in shell/commands.c + one line in the `commands` table.
  Use `vga_set_fg()` (not `vga_set_color`) inside commands so the user's `color` background is kept.
- Memory: `mm/pmm.c` = bitmap of 4 KB frames (static 128 KB bitmap covers 4 GB). Built from the Multiboot
  memory map; first 1 MB and `kernel_start..kernel_end` (linker symbols) are reserved. Returns 0 on failure.
- `mm/heap.c` = first-fit list of 16-byte headers (magic values catch bad/double kfree -> panic), merges
  adjacent free blocks, grows by >= 64 frames from the PMM.
- Paging (`arch/i386/paging.c`): identity map 0 .. end of RAM (rounded to 4 MB), so physical == virtual.
  Page 0 is NOT mapped: NULL dereference -> page fault, panic screen shows CR2. Order in kernel_main:
  pmm_init -> paging_init -> heap_init. Page tables come from the PMM before paging is switched on.
- Multitasking (`kernel/task.c`, `arch/i386/switch.asm`): up to 16 kernel threads, 8 KB kmalloc'ed stacks
  with a canary at the bottom (checked on every switch -> panic on overflow). Round robin, time slice 2 ticks,
  preempted from the timer IRQ via `task_tick()`. Task 0 = shell (boot stack), task 1 = idle (hlt + frees
  dead stacks). States: ready, running, sleeping (`task_sleep_ms`), blocked (`task_block`/`task_unblock`), dead.
- `irq_handler()` sends the EOI BEFORE calling the handler, because the timer handler may switch tasks.
- Shared data (heap, PMM, task table) is protected with `irq_save()`/`irq_restore()` (uniprocessor: cli is a lock).
- `kbd_getchar()` blocks the task; the keyboard IRQ unblocks it. Waiting loops use `task_yield()`, not `hlt`.
- Demo tasks draw only with `vga_put_at` into status bar slots; never call kprintf from a background task
  (cursor/row state is not task-safe).
- User mode: programs in `user/` are linked into the `.user` section (linker.ld, `user_start..user_end`);
  only those pages + each process's 16 KB user stack have the PTE USER bit. User code may ONLY call
  `user/ulib.c` functions (check with `nm -u build/user/*.o`), never kernel code. Compiled with
  `-fno-tree-loop-distribute-patterns` so GCC never emits hidden memset/memcpy calls.
- System calls: `int 0x80` (IDT gate DPL 3), number in EAX, args EBX/ECX/EDX, result in EAX.
  Numbers in `include/kernel/syscall.h`. Every user pointer is checked with `paging_user_can_access()`.
- TSS (`arch/i386/tss.c`, GDT entry 5): scheduler sets `esp0` = top of the next task's kernel stack.
- Exceptions with `(cs & 3) == 3` -> `process_crash()` kills the process; kernel faults still panic.
- Adding a user program: new `user/x.c` with `void x_main(void)`, then one line in the `programs` table
  in `kernel/process.c`.
- Address spaces (Phase 11): 0-1 GB = kernel identity map, page tables built at boot and SHARED by every
  page directory (never add kernel tables after boot). 1-3 GB = private per process (`paging_map`,
  `paging_alloc_user`, `paging_destroy_directory`). PMM is limited to < 1 GB (`pmm_limit`) so the kernel
  can always reach a frame through the identity map. `task->page_dir` is loaded by the scheduler.
- A process's address space is freed only after its task is dead and switched away: foreground by
  `process_wait`, background (`&`) by `process_reap()` in the idle task. `vga_putc` is irq-safe.
- RTC (`drivers/rtc.c`): reads CMOS twice until stable, handles BCD and 12-hour mode. QEMU RTC = UTC.
- Snake draws with `vga_put_at` (CP437 block/box characters), timing from `timer_ticks()`, input from
  `kbd_poll()`. Body buffer comes from `kmalloc` and is freed on exit.
- Testing tip: QEMU drops `sendkey` input while the VM is stopped (`stop`), so send keys only while running.

## Status
- [x] Phase 1 — GRUB boot, VGA text driver, colors, scrolling, memory size
- [x] Phase 2 — COM1 serial log, flat GDT (5 entries)
- [x] Phase 3 — IDT, 32 exception stubs, red panic screen with registers
- [x] Phase 3.5 — clean folder structure, recursive Makefile, kprintf/string lib, panic module
- [x] Phase 4 — PIC remap, IRQs, PIT 100 Hz + uptime clock, PS/2 keyboard (v0.4)
- [x] Phase 5 — shell: prompt, line editing, history, command table (v0.5)
- [x] Phase 6 — memory map, bitmap page frame allocator, kmalloc/kfree, `mem`, `memtest` (v0.6)
- [x] Phase 7 — Snake: arrows/WASD, score + best, speeds up, pause, game over box (v0.7)
- [x] Phase 8 — CMOS RTC `time`, paging with identity map + NULL guard page, CR2 on panic (v0.8)
- [x] Phase 9 — preemptive multitasking: kernel threads, round-robin scheduler, sleep/block, `ps` `spawn` `kill` (v0.9)
- [x] Phase 10 — user mode: TSS, ring-3 processes, `int 0x80` system calls, `run <program>`, faults kill only the process (v0.10)
- [x] Phase 11 — process isolation: page directory per process, private user space 1-3 GB, `run x &` (v0.11)

Current version: **v0.11**
