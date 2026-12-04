/* gfx.c - graphics on the Bochs/QEMU display adapter ("BGA").
 *
 * The card is found on the PCI bus (vendor 0x1234, device 0x1111); its
 * first BAR is the physical address of its video memory. We program the
 * mode through two I/O ports (0x1CE = register number, 0x1CF = value)
 * and then draw by writing 32-bit pixels (0x00RRGGBB) straight into the
 * video memory, which we map into the kernel's MMIO window.
 *
 * Text mode keeps its characters and its font in the first 256 KB of the
 * same video memory. So we switch modes with "don't clear memory" and
 * show the picture starting 256 KB further in (a Y offset): when we go
 * back to text mode, the old screen and the font are still there.
 *
 * Switching on the graphics mode also changes the old VGA registers, so
 * we save all of them first and write them back when we leave.
 *
 * Text in graphics mode uses the VGA card's own 8x16 font, copied out of
 * plane 2 of the video memory once at boot (gfx_font_init).
 */
#include "drivers/gfx.h"
#include "drivers/pci.h"
#include "arch/io.h"
#include "arch/paging.h"
#include "lib/string.h"
#include "drivers/vga.h"

#define BGA_INDEX       0x1CE
#define BGA_DATA        0x1CF
#define BGA_REG_ID      0
#define BGA_REG_XRES    1
#define BGA_REG_YRES    2
#define BGA_REG_BPP     3
#define BGA_REG_ENABLE  4
#define BGA_REG_VWIDTH  6
#define BGA_REG_VHEIGHT 7
#define BGA_REG_YOFFSET 9
#define BGA_ENABLED     0x01
#define BGA_LFB         0x40      /* linear framebuffer */
#define BGA_NOCLEAR     0x80      /* keep the video memory as it is */

#define TEXT_VRAM       (256 * 1024)   /* text mode's part of video memory */
#define FB_MAP_SIZE     (8 * 1024 * 1024)

static uint8_t *fb_base;          /* mapped video memory (0 = not mapped yet) */
static uint32_t fb_phys;          /* its physical address (PCI BAR 0) */
static uint32_t *screen;          /* the visible picture: fb_base + Y offset */
static int width, height, y_offset;
static uint8_t font[256][16];
static int have_font;

/* ---- the VGA registers of text mode: saved before graphics, restored after ---- */
static struct {
    uint8_t misc, seq[5], crtc[25], gc[9], ac[21];
} saved;

static void vga_save(void) {
    saved.misc = inb(0x3CC);
    for (int i = 0; i < 5; i++)  { outb(0x3C4, (uint8_t)i); saved.seq[i]  = inb(0x3C5); }
    for (int i = 0; i < 25; i++) { outb(0x3D4, (uint8_t)i); saved.crtc[i] = inb(0x3D5); }
    for (int i = 0; i < 9; i++)  { outb(0x3CE, (uint8_t)i); saved.gc[i]   = inb(0x3CF); }
    for (int i = 0; i < 21; i++) {               /* attribute controller: index and data share 0x3C0 */
        inb(0x3DA);                              /* reset its flip-flop to "index" */
        outb(0x3C0, (uint8_t)i);
        saved.ac[i] = inb(0x3C1);
    }
    inb(0x3DA);
    outb(0x3C0, 0x20);                           /* screen on again */
}

static void vga_restore(void) {
    outb(0x3C2, saved.misc);
    for (int i = 0; i < 5; i++) { outb(0x3C4, (uint8_t)i); outb(0x3C5, saved.seq[i]); }
    outb(0x3D4, 0x11); outb(0x3D5, saved.crtc[0x11] & 0x7F);   /* unlock CRTC registers 0-7 */
    for (int i = 0; i < 25; i++) {
        outb(0x3D4, (uint8_t)i);
        outb(0x3D5, i == 0x11 ? (saved.crtc[i] & 0x7F) : saved.crtc[i]);
    }
    outb(0x3D4, 0x11); outb(0x3D5, saved.crtc[0x11]);          /* the lock bit as it was */
    for (int i = 0; i < 9; i++) { outb(0x3CE, (uint8_t)i); outb(0x3CF, saved.gc[i]); }
    for (int i = 0; i < 21; i++) { inb(0x3DA); outb(0x3C0, (uint8_t)i); outb(0x3C0, saved.ac[i]); }
    inb(0x3DA);
    outb(0x3C0, 0x20);                           /* screen on */
}

static void bga_write(uint16_t reg, uint16_t value) { outw(BGA_INDEX, reg); outw(BGA_DATA, value); }
static uint16_t bga_read(uint16_t reg)               { outw(BGA_INDEX, reg); return inw(BGA_DATA); }

int gfx_available(void) {
    uint16_t id = bga_read(BGA_REG_ID);
    return id >= 0xB0C0 && id <= 0xB0C5;
}

int gfx_enter(int w, int h) {
    if (screen || !gfx_available() || w <= 0 || h <= 0 || w > 1280 || h > 1024) return 0;
    if (!fb_base) {
        struct pci_device d;
        if (!pci_find(0x1234, 0x1111, &d)) return 0;
        fb_phys = pci_bar(&d, 0);
        fb_base = paging_map_mmio(fb_phys, FB_MAP_SIZE);
        if (!fb_base) return 0;
    }
    y_offset = (TEXT_VRAM + w * 4 - 1) / (w * 4);          /* first line after the text area */
    if ((uint32_t)(y_offset + h) * (uint32_t)w * 4 > FB_MAP_SIZE) return 0;

    vga_use_shadow(1);                                     /* text output keeps going, out of sight */
    vga_save();
    bga_write(BGA_REG_ENABLE, 0);                          /* registers may change only when off */
    bga_write(BGA_REG_XRES, (uint16_t)w);
    bga_write(BGA_REG_YRES, (uint16_t)h);
    bga_write(BGA_REG_BPP, 32);
    bga_write(BGA_REG_VWIDTH, (uint16_t)w);
    bga_write(BGA_REG_VHEIGHT, (uint16_t)(y_offset + h));
    bga_write(BGA_REG_ENABLE, BGA_ENABLED | BGA_LFB | BGA_NOCLEAR);
    bga_write(BGA_REG_YOFFSET, (uint16_t)y_offset);
    width = w;
    height = h;
    screen = (uint32_t *)(fb_base + (uint32_t)y_offset * (uint32_t)w * 4);
    return 1;
}

void gfx_leave(void) {
    if (!screen) return;
    bga_write(BGA_REG_ENABLE, 0);
    vga_restore();                                         /* the VGA text mode shows again */
    vga_use_shadow(0);                                     /* with what was printed meanwhile */
    screen = 0;
}

int gfx_width(void)  { return width; }
int gfx_active(void) { return screen != 0; }
uint32_t gfx_screen_phys(void) { return fb_phys + (uint32_t)y_offset * (uint32_t)width * 4; }
void gfx_font_copy(uint8_t *dst) { memcpy(dst, font, sizeof font); }
int gfx_height(void) { return height; }

void gfx_pixel(int x, int y, uint32_t color) {
    if (screen && x >= 0 && y >= 0 && x < width && y < height) screen[y * width + x] = color;
}

void gfx_rect(int x, int y, int w, int h, uint32_t color) {
    if (!screen) return;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > width)  w = width - x;
    if (y + h > height) h = height - y;
    for (int j = 0; j < h; j++) {
        uint32_t *row = screen + (y + j) * width + x;
        for (int i = 0; i < w; i++) row[i] = color;
    }
}

/* Bresenham: step along the longer axis, track the error on the other */
void gfx_line(int x0, int y0, int x1, int y1, uint32_t color) {
    int dx = x1 > x0 ? x1 - x0 : x0 - x1, sx = x0 < x1 ? 1 : -1;
    int dy = y1 > y0 ? y0 - y1 : y1 - y0, sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        gfx_pixel(x0, y0, color);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void gfx_circle(int cx, int cy, int r, uint32_t color) {
    for (int y = -r; y <= r; y++) {
        int x = 0;
        while ((x + 1) * (x + 1) + y * y <= r * r) x++;     /* half width of this row */
        gfx_rect(cx - x, cy + y, 2 * x + 1, 1, color);
    }
}

void gfx_char(int x, int y, char c, uint32_t color, int scale) {
    if (!have_font) return;
    const uint8_t *glyph = font[(uint8_t)c];
    for (int row = 0; row < 16; row++)
        for (int col = 0; col < 8; col++)
            if (glyph[row] & (0x80 >> col)) gfx_rect(x + col * scale, y + row * scale, scale, scale, color);
}

void gfx_text(int x, int y, const char *s, uint32_t color, int scale) {
    for (; *s; s++, x += 8 * scale) gfx_char(x, y, *s, color, scale);
}

/* The font lives in plane 2 of the VGA memory, 32 bytes per character
 * (16 used). Normally the CPU cannot see plane 2; we switch the
 * sequencer and graphics controller to "plane 2, flat", copy it from
 * 0xA0000, then put the text-mode settings back. */
void gfx_font_init(void) {
    outw(0x3C4, 0x0402);           /* sequencer: write plane 2 only */
    outw(0x3C4, 0x0704);           /* sequencer: sequential (not odd/even) memory */
    outw(0x3CE, 0x0204);           /* graphics: read plane 2 */
    outw(0x3CE, 0x0005);           /* graphics: no odd/even */
    outw(0x3CE, 0x0406);           /* graphics: memory at 0xA0000, 64 KB */

    const uint8_t *vram = P2V(0xA0000);
    for (int c = 0; c < 256; c++) memcpy(font[c], vram + c * 32, 16);

    outw(0x3C4, 0x0302);           /* back to text mode: planes 0 and 1 */
    outw(0x3C4, 0x0304);           /* odd/even */
    outw(0x3CE, 0x0004);           /* read plane 0 */
    outw(0x3CE, 0x1005);           /* odd/even */
    outw(0x3CE, 0x0E06);           /* memory at 0xB8000 */
    have_font = 1;
}
