/* mouse.c - PS/2 mouse driver.
 *
 * The mouse hangs off the same 8042 controller as the keyboard (its
 * "auxiliary" port). Commands for the mouse go through the controller:
 * write 0xD4 to port 0x64, then the byte to port 0x60. The mouse answers
 * 0xFA (ACK) to every command.
 *
 * Once "streaming" is on, every movement sends a 3-byte packet on IRQ 12:
 *   byte 0: bit 0 left, bit 1 right, bit 2 middle, bit 3 always 1,
 *           bit 4 X sign, bit 5 Y sign, bits 6-7 overflow
 *   byte 1: X movement (9-bit two's complement with the sign bit above)
 *   byte 2: Y movement (positive = UP, the opposite of the screen)
 * We add the movements to a position kept inside the screen.
 */
#include "drivers/mouse.h"
#include "arch/io.h"
#include "arch/irq.h"

#define DATA    0x60
#define STATUS  0x64       /* read: status, write: controller command */
#define OUT_FULL 0x01      /* a byte is waiting in port 0x60 */
#define IN_FULL  0x02      /* the controller is still busy with our last byte */
#define IRQ_MOUSE 12

static volatile int mx, my, mbuttons;
static int max_x = 799, max_y = 599;
static uint8_t packet[3];
static int got;                     /* bytes of the current packet */
static volatile uint32_t packets;

/* Short timeouts: a missing mouse must not hang the boot */
static int wait_write(void) {
    for (int i = 0; i < 100000; i++) if (!(inb(STATUS) & IN_FULL)) return 1;
    return 0;
}
static int wait_read(void) {
    for (int i = 0; i < 100000; i++) if (inb(STATUS) & OUT_FULL) return 1;
    return 0;
}

static void controller_cmd(uint8_t cmd) { wait_write(); outb(STATUS, cmd); }

/* Send a byte to the mouse and wait for its ACK */
static int mouse_cmd(uint8_t b) {
    controller_cmd(0xD4);           /* "the next data byte is for the mouse" */
    wait_write();
    outb(DATA, b);
    return wait_read() && inb(DATA) == 0xFA;
}

static void mouse_irq(struct registers *r) {
    (void)r;
    if (!(inb(STATUS) & OUT_FULL)) return;
    uint8_t b = inb(DATA);
    if (got == 0 && !(b & 0x08)) return;          /* not a first byte: resynchronise */
    packet[got++] = b;
    if (got < 3) return;
    got = 0;
    if (packet[0] & 0xC0) return;                 /* overflow: the numbers are garbage */

    int dx = packet[1] - ((packet[0] & 0x10) ? 256 : 0);
    int dy = packet[2] - ((packet[0] & 0x20) ? 256 : 0);
    int x = mx + dx, y = my - dy;                 /* the mouse's Y points up */
    mx = x < 0 ? 0 : x > max_x ? max_x : x;
    my = y < 0 ? 0 : y > max_y ? max_y : y;
    mbuttons = packet[0] & 7;
    packets++;
}

int mouse_init(void) {
    uint32_t flags = irq_save();                  /* the keyboard IRQ must not eat our answers */
    controller_cmd(0xA8);                         /* enable the auxiliary (mouse) port */
    while (inb(STATUS) & OUT_FULL) inb(DATA);

    controller_cmd(0x20);                         /* read the controller configuration byte */
    uint8_t config = wait_read() ? inb(DATA) : 0;
    config |= 0x02;                               /* IRQ 12 on */
    config &= (uint8_t)~0x20;                     /* mouse clock on */
    controller_cmd(0x60);                         /* write it back */
    wait_write();
    outb(DATA, config);

    int ok = mouse_cmd(0xF6)                      /* default settings */
          && mouse_cmd(0xF4);                     /* start streaming packets */
    while (inb(STATUS) & OUT_FULL) inb(DATA);
    irq_restore(flags);
    if (ok) irq_install_handler(IRQ_MOUSE, mouse_irq);
    mouse_set_bounds(800, 600);
    return ok;
}

void mouse_set_bounds(int width, int height) {
    uint32_t flags = irq_save();
    max_x = width - 1;
    max_y = height - 1;
    mx = width / 2;
    my = height / 2;
    irq_restore(flags);
}

void mouse_get(int *x, int *y, int *buttons) {
    uint32_t flags = irq_save();
    *x = mx;
    *y = my;
    *buttons = mbuttons;
    irq_restore(flags);
}

uint32_t mouse_packets(void) { return packets; }
