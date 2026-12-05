/* vga.c - VGA text mode driver.
 * The screen is an 80x25 array of 16-bit cells at address 0xB8000:
 * low byte = character, high byte = color (4 bits bg, 4 bits fg).
 *
 * Optionally row 0 is a status bar (title + clock). Then normal text
 * lives in rows 1-24 and scrolling never touches the bar.
 *
 * Scrollback: a line that leaves the top of the screen is kept in a ring
 * of HISTORY_LINES lines. Page Up / Page Down look through it: the live
 * rows are set aside, older lines are drawn instead, and any new output
 * or key press puts the live screen back first.
 */
#include "arch/memlayout.h"
#include "drivers/vga.h"
#include "arch/io.h"
#include "arch/irq.h"

static volatile uint16_t *const TEXT_MEM = (uint16_t *)(KERNEL_BASE + 0xB8000);   /* physical 0xB8000 */
/* Where we draw: the real text memory, or (while the screen shows graphics,
 * where 0xB8000 does not reach the text any more) a shadow copy */
static uint16_t shadow[VGA_WIDTH * VGA_HEIGHT];
static volatile uint16_t *VGA = (uint16_t *)(KERNEL_BASE + 0xB8000);

static int row, col;
static int top = 0;                    /* first text row: 0, or 1 with status bar */
static uint8_t cur_color = VGA_COLOR(LIGHT_GREY, BLACK);

static inline uint16_t cell(char c, uint8_t color) {
    return (uint16_t)(uint8_t)c | (uint16_t)color << 8;
}

#define HISTORY_LINES 500
static uint16_t history[HISTORY_LINES][VGA_WIDTH];
static uint16_t live[VGA_WIDTH * VGA_HEIGHT];   /* the real screen while we look back */
static int history_next, history_count;
static int view;                                /* lines looked back; 0 = live screen */

static void history_add(int y) {
    for (int x = 0; x < VGA_WIDTH; x++) history[history_next][x] = VGA[y * VGA_WIDTH + x];
    history_next = (history_next + 1) % HISTORY_LINES;
    if (history_count < HISTORY_LINES) history_count++;
}

static void set_cursor(uint16_t pos) {
    outb(0x3D4, 0x0F); outb(0x3D5, (uint8_t)(pos & 0xFF));
    outb(0x3D4, 0x0E); outb(0x3D5, (uint8_t)(pos >> 8));
}

static void move_cursor(void) {
    if (VGA == shadow) return;
    set_cursor((uint16_t)(row * VGA_WIDTH + col));
}

/* leave the scrollback view (call with interrupts off) */
static void view_end(void) {
    if (!view) return;
    for (int i = top * VGA_WIDTH; i < VGA_WIDTH * VGA_HEIGHT; i++) VGA[i] = live[i];
    view = 0;
    move_cursor();
}

void vga_view_live(void) {
    uint32_t flags = irq_save();
    view_end();
    irq_restore(flags);
}

void vga_view_scroll(int pages) {
    uint32_t flags = irq_save();
    int rows = VGA_HEIGHT - top;
    int target = view + pages * (rows - 1);
    if (target > history_count) target = history_count;
    if (VGA == shadow || target <= 0) {          /* graphics mode, or back at the bottom */
        view_end();
        irq_restore(flags);
        return;
    }
    if (!view)
        for (int i = 0; i < VGA_WIDTH * VGA_HEIGHT; i++) live[i] = VGA[i];
    view = target;
    int first = history_count - view;            /* line shown in the top text row */
    int oldest = (history_next - history_count + HISTORY_LINES) % HISTORY_LINES;
    for (int y = 0; y < rows; y++) {
        int n = first + y;                       /* history lines, then the live ones */
        const uint16_t *src = n < history_count
            ? history[(oldest + n) % HISTORY_LINES]
            : &live[(top + n - history_count) * VGA_WIDTH];
        for (int x = 0; x < VGA_WIDTH; x++) VGA[(top + y) * VGA_WIDTH + x] = src[x];
    }
    set_cursor(VGA_WIDTH * VGA_HEIGHT);          /* off the screen */
    irq_restore(flags);
}

void vga_use_shadow(int on) {
    uint32_t flags = irq_save();
    view_end();
    if (on && VGA != shadow) {
        for (int i = 0; i < VGA_WIDTH * VGA_HEIGHT; i++) shadow[i] = TEXT_MEM[i];
        VGA = shadow;
    } else if (!on && VGA == shadow) {
        for (int i = 0; i < VGA_WIDTH * VGA_HEIGHT; i++) TEXT_MEM[i] = shadow[i];
        VGA = TEXT_MEM;
        move_cursor();
    }
    irq_restore(flags);
}

void    vga_set_color(enum color fg, enum color bg) { cur_color = VGA_COLOR(fg, bg); }
uint8_t vga_get_color(void)                         { return cur_color; }
void    vga_set_color_raw(uint8_t color)            { cur_color = color; }
void    vga_set_fg(enum color fg)                   { cur_color = (cur_color & 0xF0) | fg; }

void vga_clear(void) {
    uint32_t flags = irq_save();
    view_end();
    int used = row + (col > 0);                  /* keep what is about to be wiped */
    for (int y = top; y < used && y < VGA_HEIGHT; y++) history_add(y);
    for (int i = top * VGA_WIDTH; i < VGA_WIDTH * VGA_HEIGHT; i++) VGA[i] = cell(' ', cur_color);
    row = top; col = 0;
    move_cursor();
    irq_restore(flags);
}

static void scroll(void) {
    history_add(top);
    for (int i = top * VGA_WIDTH; i < VGA_WIDTH * (VGA_HEIGHT - 1); i++) VGA[i] = VGA[i + VGA_WIDTH];
    for (int x = 0; x < VGA_WIDTH; x++) VGA[(VGA_HEIGHT - 1) * VGA_WIDTH + x] = cell(' ', cur_color);
    row = VGA_HEIGHT - 1;
}

static void putc_unlocked(char c) {
    switch (c) {
    case '\n': col = 0; row++; break;
    case '\r': col = 0; break;
    case '\t': do putc_unlocked(' '); while (col % 4); return;
    case '\b':                                 /* step back and erase */
        if (col > 0) col--;
        else if (row > top) { row--; col = VGA_WIDTH - 1; }
        VGA[row * VGA_WIDTH + col] = cell(' ', cur_color);
        break;
    default:
        VGA[row * VGA_WIDTH + col] = cell(c, cur_color);
        if (++col == VGA_WIDTH) { col = 0; row++; }
    }
    if (row == VGA_HEIGHT) scroll();
    move_cursor();
}

/* Several tasks may print at once: each character is placed with
 * interrupts off, so row/col can never be changed halfway. */
void vga_putc(char c) {
    uint32_t flags = irq_save();
    view_end();
    putc_unlocked(c);
    irq_restore(flags);
}

void vga_write(const char *s) { while (*s) vga_putc(*s++); }

void vga_put_at(int x, int y, char c, uint8_t color) {
    if (y >= top) vga_view_live();               /* the status bar does not disturb scrollback */
    if (x >= 0 && x < VGA_WIDTH && y >= 0 && y < VGA_HEIGHT)
        VGA[y * VGA_WIDTH + x] = cell(c, color);
}

void vga_write_at(int x, int y, const char *s, uint8_t color) {
    while (*s) vga_put_at(x++, y, *s++, color);
}

void vga_cursor_visible(int on) {
    outb(0x3D4, 0x0A);                       /* cursor start register     */
    outb(0x3D5, on ? 0x0E : 0x20);           /* bit 5 = hide the cursor   */
    if (on) { outb(0x3D4, 0x0B); outb(0x3D5, 0x0F); }   /* underline shape */
}

void vga_status_bar(const char *title) {
    top = 1;
    for (int x = 0; x < VGA_WIDTH; x++) vga_put_at(x, 0, ' ', VGA_STATUS_COLOR);
    vga_write_at(1, 0, title, VGA_STATUS_COLOR);
    if (row < top) { row = top; col = 0; move_cursor(); }
}

void vga_status_bar_off(void) { vga_view_live(); top = 0; }
