/* rtc.c - read the date and time from the CMOS Real Time Clock.
 *
 * The CMOS chip is read through two ports: write a register number to
 * 0x70, read its value from 0x71. Values are often in BCD (0x59 = 59)
 * and the hour may be in 12-hour format; status register B tells us.
 * The clock updates itself once a second, so we read until we get the
 * same answer twice in a row (otherwise we might catch it mid-update).
 * In QEMU the RTC runs on UTC.
 */
#include "drivers/rtc.h"
#include "arch/io.h"

#define CMOS_ADDR 0x70
#define CMOS_DATA 0x71

static uint8_t cmos(uint8_t reg) {
    outb(CMOS_ADDR, reg);
    return inb(CMOS_DATA);
}

static int updating(void) { return cmos(0x0A) & 0x80; }

static void read_raw(struct rtc_time *t, uint8_t *century) {
    while (updating()) { }
    t->second = cmos(0x00);
    t->minute = cmos(0x02);
    t->hour   = cmos(0x04);
    t->day    = cmos(0x07);
    t->month  = cmos(0x08);
    t->year   = cmos(0x09);
    *century  = cmos(0x32);          /* common, but not guaranteed */
}

static uint8_t bcd(uint8_t v) { return (v & 0x0F) + (v >> 4) * 10; }

void rtc_read(struct rtc_time *t) {
    struct rtc_time a, b;
    uint8_t ca, cb;
    read_raw(&b, &cb);
    do {                             /* repeat until two reads agree */
        a = b; ca = cb;
        read_raw(&b, &cb);
    } while (a.second != b.second || a.minute != b.minute || a.hour != b.hour ||
             a.day != b.day || a.month != b.month || a.year != b.year);

    uint8_t regb = cmos(0x0B);
    int pm = a.hour & 0x80;
    a.hour &= 0x7F;
    if (!(regb & 0x04)) {            /* BCD mode: convert to binary */
        a.second = bcd(a.second); a.minute = bcd(a.minute); a.hour = bcd(a.hour);
        a.day = bcd(a.day); a.month = bcd(a.month); a.year = bcd((uint8_t)a.year);
        ca = bcd(ca);
    }
    if (!(regb & 0x02)) {            /* 12-hour mode: convert to 24-hour */
        if (a.hour == 12) a.hour = 0;
        if (pm) a.hour += 12;
    }
    a.year += (ca >= 19 && ca <= 30) ? ca * 100 : 2000;
    *t = a;
}

const char *rtc_weekday(const struct rtc_time *t) {
    static const char *names[7] = { "Sunday", "Monday", "Tuesday", "Wednesday",
                                    "Thursday", "Friday", "Saturday" };
    /* Sakamoto's method */
    static const int off[12] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
    int y = t->year - (t->month < 3);
    return names[(y + y / 4 - y / 100 + y / 400 + off[t->month - 1] + t->day) % 7];
}
