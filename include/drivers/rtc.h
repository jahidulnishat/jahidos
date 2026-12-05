/* rtc.h - the CMOS Real Time Clock (battery-backed date and time) */
#ifndef DRIVERS_RTC_H
#define DRIVERS_RTC_H
#include <stdint.h>

struct rtc_time {
    uint16_t year;
    uint8_t  month, day, hour, minute, second;
};

/* The hardware clock runs on UTC (QEMU's does). Local time = UTC + this. */
#define TIMEZONE_HOURS 6
#define TIMEZONE_NAME  "Bangladesh time, UTC+6"

void rtc_read(struct rtc_time *t);         /* UTC */
void rtc_read_local(struct rtc_time *t);   /* UTC + TIMEZONE_HOURS, date carried over */
const char *rtc_weekday(const struct rtc_time *t);   /* "Monday" ... */

#endif
