/* gfxdemo.c - the `gfx` command: switch to 800x600 with 32-bit color,
 * draw a gradient, shapes, text and a Mandelbrot set, wait for a key and
 * go back to the text screen.
 *
 * The kernel does not use the FPU, so the Mandelbrot set is computed with
 * fixed-point numbers: an int holds value * 65536 ("16.16"). Products
 * go through 64 bits and are shifted back down. */
#include "apps/gfxdemo.h"
#include "drivers/gfx.h"
#include "drivers/keyboard.h"
#include "drivers/vga.h"
#include "lib/kprintf.h"

#define W 800
#define H 600
#define FIX(x)   ((int32_t)((x) * 65536))
#define MUL(a, b) ((int32_t)(((int64_t)(a) * (b)) >> 16))

/* A rainbow: position 0..1535 -> a bright color */
static uint32_t hue(int h) {
    h %= 1536;
    int x = h % 256;
    switch (h / 256) {
    case 0:  return RGB(255, x, 0);
    case 1:  return RGB(255 - x, 255, 0);
    case 2:  return RGB(0, 255, x);
    case 3:  return RGB(0, 255 - x, 255);
    case 4:  return RGB(x, 0, 255);
    default: return RGB(255, 0, 255 - x);
    }
}

static void mandelbrot(int bx, int by, int bw, int bh) {
    const int max_iter = 64;
    for (int py = 0; py < bh; py++) {
        int32_t ci = FIX(-1.2) + (int32_t)((int64_t)FIX(2.4) * py / bh);
        for (int px = 0; px < bw; px++) {
            int32_t cr = FIX(-2.2) + (int32_t)((int64_t)FIX(3.2) * px / bw);
            int32_t zr = 0, zi = 0;
            int i = 0;
            while (i < max_iter) {
                int32_t zr2 = MUL(zr, zr), zi2 = MUL(zi, zi);
                if (zr2 + zi2 > FIX(4)) break;          /* escaped: not in the set */
                zi = 2 * MUL(zr, zi) + ci;
                zr = zr2 - zi2 + cr;
                i++;
            }
            gfx_pixel(bx + px, by + py, i == max_iter ? RGB(0, 0, 0) : hue(i * 48));
        }
    }
}

void gfxdemo_run(void) {
    if (!gfx_available()) { kprintf("No Bochs/QEMU graphics adapter (start QEMU with -vga std).\n"); return; }
    if (!gfx_enter(W, H)) { kprintf("Could not switch to %dx%d.\n", W, H); return; }

    for (int y = 0; y < H; y++)                         /* background: a vertical gradient */
        gfx_rect(0, y, W, 1, RGB(10 + y * 40 / H, 10 + y * 20 / H, 40 + y * 100 / H));

    gfx_text(24, 20, "JahidOS", RGB(255, 255, 255), 4);
    gfx_text(26, 88, "800 x 600, 32-bit color, drawn by the kernel", RGB(180, 200, 255), 1);

    for (int x = 0; x < W - 48; x++)                    /* a rainbow bar */
        gfx_rect(24 + x, 118, 1, 14, hue(x * 1536 / (W - 48)));

    /* shapes */
    gfx_circle(110, 230, 70, RGB(230, 60, 60));
    gfx_circle(190, 260, 60, RGB(60, 200, 90));
    gfx_circle(130, 320, 50, RGB(70, 120, 240));
    gfx_rect(40, 400, 200, 120, RGB(250, 200, 40));
    gfx_rect(52, 412, 176, 96, RGB(30, 30, 60));
    gfx_text(60, 444, "rectangles", RGB(250, 200, 40), 2);
    for (int i = 0; i <= 16; i++)                       /* a fan of lines */
        gfx_line(300, 540, 250 + i * 6, 390, hue(i * 90));

    /* the Mandelbrot set, framed */
    gfx_rect(366, 156, 412, 312, RGB(255, 255, 255));
    mandelbrot(372, 162, 400, 300);
    gfx_text(372, 476, "Mandelbrot set, fixed-point math", RGB(255, 255, 255), 1);

    gfx_text(24, H - 36, "Press any key to go back to text mode.", RGB(255, 255, 120), 2);

    kbd_flush();
    kbd_getchar();
    gfx_leave();
    kprintf("Back in text mode.\n");
}
