/* gfx.h - graphics mode with a linear framebuffer (Bochs/QEMU "BGA" video card) */
#ifndef DRIVERS_GFX_H
#define DRIVERS_GFX_H
#include <stdint.h>

#define RGB(r, g, b) ((uint32_t)(r) << 16 | (uint32_t)(g) << 8 | (uint32_t)(b))

int  gfx_available(void);                       /* is there a BGA card? */
int  gfx_enter(int width, int height);          /* 32-bit color mode; 1 = ok */
void gfx_leave(void);                           /* back to the 80x25 text screen */
int  gfx_width(void);
int  gfx_height(void);
int  gfx_active(void);                         /* in graphics mode now? */
uint32_t gfx_screen_phys(void);                /* physical address of the visible picture */
void gfx_font_copy(uint8_t *dst);              /* the 8x16 font: 256 x 16 bytes */

void gfx_pixel(int x, int y, uint32_t color);
void gfx_rect(int x, int y, int w, int h, uint32_t color);           /* filled */
void gfx_line(int x0, int y0, int x1, int y1, uint32_t color);
void gfx_circle(int cx, int cy, int r, uint32_t color);              /* filled */
void gfx_char(int x, int y, char c, uint32_t color, int scale);      /* 8x16 VGA font */
void gfx_text(int x, int y, const char *s, uint32_t color, int scale);

/* Copy the 8x16 font out of the VGA card (call once, in text mode) */
void gfx_font_init(void);

#endif
