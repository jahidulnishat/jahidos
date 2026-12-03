/* rtc.h - the CMOS Real Time Clock (battery-backed date and time) */
#ifndef DRIVERS_RTC_H
#define DRIVERS_RTC_H
#include <stdint.h>

struct rtc_time {
    uint16_t year;
    uint8_t  month, day, hour, minute, second;
};

void rtc_read(struct rtc_time *t);
const char *rtc_weekday(const struct rtc_time *t);   /* "Monday" ... */

#endif
