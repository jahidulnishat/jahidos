/* timer.h - PIT (Programmable Interval Timer) on IRQ 0 */
#ifndef DRIVERS_TIMER_H
#define DRIVERS_TIMER_H
#include <stdint.h>

#define TIMER_HZ 100                     /* 100 ticks per second = 10 ms each */

void     timer_init(void);
uint32_t timer_ticks(void);              /* ticks since boot */
uint32_t timer_uptime_seconds(void);
void     timer_sleep_ms(uint32_t ms);    /* wait, sleeping the CPU between ticks */

#endif
