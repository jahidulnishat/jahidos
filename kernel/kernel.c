/* kernel.c - JahidOS kernel entry point.
 * kernel_main() only brings the machine up, one subsystem at a time,
 * in the right order. The real work lives in the other folders.
 */
#include "arch/memlayout.h"
#include <stdint.h>
#include "kernel/multiboot.h"
#include "kernel/version.h"
#include "drivers/vga.h"
#include "drivers/gfx.h"
#include "net/net.h"
#include "net/dhcp.h"
#include "drivers/serial.h"
#include "arch/gdt.h"
#include "arch/idt.h"
#include "arch/irq.h"
#include "drivers/timer.h"
#include "drivers/mouse.h"
#include "arch/smp.h"
#include "drivers/keyboard.h"
#include "lib/kprintf.h"
#include "shell/shell.h"
#include "mm/pmm.h"
#include "mm/heap.h"
#include "arch/paging.h"
#include "arch/tss.h"
#include "kernel/task.h"
#include "kernel/process.h"
#include "kernel/modules.h"
#include "drivers/ata.h"
#include "fs/fat.h"

/* Print a status line on screen AND in the serial log */
static void ok(const char *msg) {
    vga_set_color(LIGHT_GREEN, BLACK); kprintf("[ ok ] ");
    vga_set_color(LIGHT_GREY, BLACK);  kprintf("%s\n", msg);
    klog("[ ok ] %s\n", msg);
}

static void fail(const char *msg) {
    vga_set_color(LIGHT_RED, BLACK);   kprintf("[fail] ");
    vga_set_color(LIGHT_GREY, BLACK);  kprintf("%s\n", msg);
    klog("[fail] %s\n", msg);
}

/* Read the current code segment register (to prove the GDT is live) */
static uint16_t read_cs(void) {
    uint16_t cs;
    __asm__ volatile ("mov %%cs, %0" : "=r"(cs));
    return cs;
}

/* Deliberately crash, to test the panic screen.
 * Build with:  make clean && make run TEST=DIVZERO   (or TEST=UD2) */
static void run_crash_test(void) {
#if defined(TEST_DIVZERO)
    kprintf("\nTest: dividing by zero in 3... 2... 1...\n");
    volatile int a = 42, b = 0;
    volatile int c = a / b;
    (void)c;
#elif defined(TEST_UD2)
    kprintf("\nTest: executing an invalid instruction...\n");
    __asm__ volatile ("ud2");
#endif
}

static void banner(void) {
    vga_set_color(LIGHT_CYAN, BLACK);
    kprintf("     _       _     _     _  ___  ____  \n");
    kprintf("    | | __ _| |__ (_) __| |/ _ \\/ ___| \n");
    kprintf(" _  | |/ _` | '_ \\| |/ _` | | | \\___ \\ \n");
    kprintf("| |_| | (_| | | | | | (_| | |_| |___) |\n");
    kprintf(" \\___/ \\__,_|_| |_|_|\\__,_|\\___/|____/ \n\n");
    vga_set_color(YELLOW, BLACK);
    kprintf("JahidOS v%s - booting...\n\n", JAHIDOS_VERSION);
}

/* ---------- Entry point (called from boot/boot.asm) ---------- */
void kernel_main(uint32_t magic, uint32_t mbi_phys) {
    struct multiboot_info *mbi = P2V(mbi_phys);   /* GRUB passes a physical address */
    vga_set_color(LIGHT_GREY, BLACK);
    vga_clear();
    vga_status_bar("JahidOS v" JAHIDOS_VERSION);
    int serial_ok = (serial_init() == 0);
    klog("\n=== JahidOS v%s serial log ===\n", JAHIDOS_VERSION);

    banner();

    if (magic != MULTIBOOT_MAGIC) {
        vga_set_color(WHITE, RED);
        kprintf("PANIC: not loaded by a Multiboot bootloader!\n");
        return;
    }
    ok("Multiboot handshake");
    ok("VGA text driver");
    if (serial_ok) ok("Serial debug port (COM1)");
    else           fail("Serial debug port (COM1)");

    gdt_init();
    tss_init();
    ok("GDT + TSS loaded (kernel and user segments)");
    klog("       CS = 0x%08X (expect 0x08)\n", read_cs());

    idt_init();
    ok("IDT loaded (32 exceptions + int 0x80 system calls)");

    irq_init();
    ok("PIC remapped (IRQ 0-15 -> interrupts 32-47)");
    timer_init();
    ok("PIT timer at 100 Hz");
    keyboard_init();
    ok("PS/2 keyboard");
    if (mouse_init()) ok("PS/2 mouse (IRQ 12)");
    else              fail("PS/2 mouse: no answer");
    interrupts_enable();
    ok("Interrupts enabled");

    pmm_init(mbi);
    modules_init(mbi);                    /* reserve GRUB's modules before anything allocates */
    char msg[64];
    ksnprintf(msg, sizeof msg, "Page frame allocator: %u MB usable, %u frames free",
              pmm_total_frames() * 4 / 1024, pmm_total_frames() - pmm_used_frames());
    ok(msg);
    paging_init();
    ksnprintf(msg, sizeof msg, "Paging: higher-half kernel, %u MB RAM at 0xC0000000",
              paging_mapped_bytes() / (1024 * 1024));
    ok(msg);
    heap_init();
    ok("Kernel heap (kmalloc / kfree)");
    gfx_font_init();                      /* copy the VGA font while we are in text mode */
    if (gfx_available()) ok("Graphics adapter: Bochs/QEMU BGA (try 'gfx')");
    ksnprintf(msg, sizeof msg, "%d user programs loaded by GRUB (ELF modules)", modules_count());
    ok(msg);
    task_init();
    process_init();                    /* Ctrl+C stops the foreground program */
    ok("Multitasking: round-robin scheduler (shell + idle task)");

    if (ata_init() == 0) {
        ksnprintf(msg, sizeof msg, "ATA disk: %s, %u MB", ata_model(), ata_sectors() / 2048);
        ok(msg);
        int err = fat_mount();
        if (err == FS_OK) {
            ksnprintf(msg, sizeof msg, "FAT16 filesystem '%s' mounted", fat_label());
            ok(msg);
        } else {
            fail("No FAT16 filesystem on the disk");
        }
    } else {
        fail("No hard disk (files disabled; run with: make run)");
    }

    if (net_init()) {
        char mac[18], ip[16];
        net_format_mac(net_cfg.mac, mac);
        ksnprintf(msg, sizeof msg, "Network card: Intel e1000, MAC %s", mac);
        ok(msg);
        if (dhcp_configure(3000) == 0) {
            net_format_ip(net_cfg.ip, ip);
            ksnprintf(msg, sizeof msg, "DHCP: address %s (try 'ping 10.0.2.2')", ip);
            ok(msg);
        } else {
            fail("DHCP: no answer (set an address with ifconfig)");
        }
    }

    smp_init();                           /* wake the other CPUs */
    ksnprintf(msg, sizeof msg, "SMP: %d of %d CPUs running (try 'smp')", smp_online(), smp_cpus());
    if (smp_online() == smp_cpus()) ok(msg); else fail(msg);

    run_crash_test();

    shell_run();                          /* never returns */
}
