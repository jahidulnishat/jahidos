/* vga.h - VGA text mode screen driver (80x25 characters) */
#ifndef DRIVERS_VGA_H
#define DRIVERS_VGA_H
#include <stdint.h>

#define VGA_WIDTH  80
#define VGA_HEIGHT 25

enum color {
    BLACK = 0, BLUE = 1, GREEN = 2, CYAN = 3, RED = 4, MAGENTA = 5,
    BROWN = 6, LIGHT_GREY = 7, DARK_GREY = 8, LIGHT_BLUE = 9,
    LIGHT_GREEN = 10, LIGHT_CYAN = 11, LIGHT_RED = 12, PINK = 13,
    YELLOW = 14, WHITE = 15
};

#define VGA_COLOR(fg, bg) ((uint8_t)((fg) | (bg) << 4))

/* ---- normal text output (cursor, scrolling) ---- */
void    vga_set_color(enum color fg, enum color bg);
uint8_t vga_get_color(void);
void    vga_set_color_raw(uint8_t color);
void    vga_set_fg(enum color fg);    /* change only the text color, keep the background */
void    vga_clear(void);              /* clear the text area, cursor to top-left */
void    vga_putc(char c);             /* handles \n, \r, \t and \b (backspace)    */
void    vga_write(const char *s);

/* ---- direct drawing: no cursor, no scrolling (status bar, games) ---- */
void vga_put_at(int x, int y, char c, uint8_t color);
void vga_write_at(int x, int y, const char *s, uint8_t color);
void vga_cursor_visible(int on);
/* 1: text goes to a hidden copy (graphics mode is on); 0: show it again */
void vga_use_shadow(int on);

/* ---- scrollback: look at lines that have left the screen ---- */
void vga_view_scroll(int pages);      /* + = older (Page Up), - = newer (Page Down) */
void vga_view_live(void);             /* back to the live screen */

/* ---- status bar: row 0 is reserved, text scrolls in rows 1-24 ---- */
#define VGA_STATUS_COLOR VGA_COLOR(BLACK, LIGHT_GREY)
void vga_status_bar(const char *title);   /* turn it on and draw the title */
void vga_status_bar_off(void);            /* whole screen for text again   */

#endif
