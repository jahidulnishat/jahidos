/* reboot.c - restart the PC.
 * The classic trick: ask the PS/2 keyboard controller to pulse the CPU's
 * reset line (command 0xFE). If that does not work, cause a "triple fault"
 * by loading an empty IDT and raising an interrupt - the CPU then resets.
 */
#include <stdint.h>
#include "arch/reboot.h"
#include "arch/io.h"

void reboot(void) {
    __asm__ volatile ("cli");
    while (inb(0x64) & 0x02) { }          /* wait until the controller can take a command */
    outb(0x64, 0xFE);                     /* pulse the reset line */

    /* Plan B: triple fault */
    struct { uint16_t limit; uint32_t base; } __attribute__((packed)) empty = { 0, 0 };
    __asm__ volatile ("lidt %0; int $3" : : "m"(empty));
    for (;;) __asm__ volatile ("hlt");
}
