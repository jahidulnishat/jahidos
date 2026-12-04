/* timer.c - the PIT (Programmable Interval Timer, Intel 8253/8254).
 *
 * The PIT has a 1.193182 MHz clock. We tell channel 0 to count down from
 * 1193182 / 100 = 11931 and raise IRQ 0 each time it reaches zero,
 * so we get a "tick" 100 times per second. Counting ticks = uptime.
 * Once per second we redraw the uptime clock in the status bar.
 */
#include "drivers/timer.h"
#include "drivers/vga.h"
#include "arch/irq.h"
#include "arch/io.h"
#include "lib/kprintf.h"
#include "kernel/task.h"

#define PIT_FREQ     1193182
#define PIT_CHANNEL0 0x40
#define PIT_COMMAND  0x43

static volatile uint32_t ticks;

/* Draw "up 00:01:23" in the top-right corner (status bar) */
static void draw_clock(void) {
    uint32_t s = ticks / TIMER_HZ;
    char buf[24];
    ksnprintf(buf, sizeof buf, " up %02u:%02u:%02u ", s / 3600, (s / 60) % 60, s % 60);
    vga_write_at(VGA_WIDTH - 13, 0, buf, VGA_STATUS_COLOR);
}

static void timer_irq(struct registers *r) {
    (void)r;
    ticks++;
    if (ticks % TIMER_HZ == 0) draw_clock();
    task_tick();                            /* maybe switch to another task */
}

void timer_init(void) {
    uint16_t divisor = PIT_FREQ / TIMER_HZ;
    outb(PIT_COMMAND, 0x36);                /* channel 0, low+high byte, mode 3 (square wave) */
    outb(PIT_CHANNEL0, divisor & 0xFF);
    outb(PIT_CHANNEL0, divisor >> 8);
    irq_install_handler(IRQ_TIMER, timer_irq);
    draw_clock();
}

uint32_t timer_ticks(void)          { return ticks; }
uint32_t timer_uptime_seconds(void) { return ticks / TIMER_HZ; }

void timer_sleep_ms(uint32_t ms) {
    uint32_t end = ticks + (ms * TIMER_HZ + 999) / 1000;
    while ((int32_t)(end - ticks) > 0)
        task_yield();                       /* let other tasks run meanwhile */
}
