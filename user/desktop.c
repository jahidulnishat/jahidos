/* desktop.c - a small window system, running as an ordinary user program.
 *
 * gfx_open() switches the screen to 800x600 and maps the video memory
 * into this program, so drawing is just writing pixels. Every frame is
 * built in a back buffer (no flicker) and then copied to the screen:
 *   background -> windows, bottom to top -> taskbar -> mouse pointer
 *
 * Windows can be dragged by their title bar, raised by a click, closed
 * with [x] and reopened from the taskbar. Keys go to the top window.
 *   Paint:  draw with the left button, pick a colour, right click clears
 *   Notes:  type text (Backspace, Enter)
 *   Clock:  the uptime and a bouncing ball
 *   About:  what this is
 * Esc or the Exit button quits; Ctrl+C works too (the kernel then puts the
 * text screen back by itself).
 */
#include "user/ulib.h"

#define W        800
#define H        600
#define TITLE_H  20
#define BAR_H    28                       /* taskbar at the bottom */
#define RGB(r, g, b) ((uint32_t)(r) << 16 | (uint32_t)(g) << 8 | (uint32_t)(b))

static struct gfxinfo gi;                 /* screen address + font */
static uint32_t *screen, *back, *wallpaper;

/* ---------------- drawing into the back buffer (always clipped) ---------------- */

static void copy32(uint32_t *d, const uint32_t *s, uint32_t n) {
    __asm__ volatile ("rep movsl" : "+D"(d), "+S"(s), "+c"(n) : : "memory");
}

static void fill(int x, int y, int w, int h, uint32_t c) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > W) w = W - x;
    if (y + h > H) h = H - y;
    if (w <= 0 || h <= 0) return;
    for (int j = 0; j < h; j++) {
        uint32_t *p = back + (y + j) * W + x;
        uint32_t n = (uint32_t)w;
        __asm__ volatile ("rep stosl" : "+D"(p), "+c"(n) : "a"(c) : "memory");
    }
}

static void frame(int x, int y, int w, int h, uint32_t c) {    /* 1-pixel outline */
    fill(x, y, w, 1, c); fill(x, y + h - 1, w, 1, c);
    fill(x, y, 1, h, c); fill(x + w - 1, y, 1, h, c);
}

static void glyph(int x, int y, unsigned char ch, uint32_t c, int scale) {
    for (int row = 0; row < 16; row++) {
        uint8_t bits = gi.font[ch * 16 + row];
        for (int col = 0; col < 8; col++)
            if (bits & (0x80 >> col)) fill(x + col * scale, y + row * scale, scale, scale, c);
    }
}

static void text(int x, int y, const char *s, uint32_t c, int scale) {
    for (; *s; s++, x += 8 * scale) glyph(x, y, (unsigned char)*s, c, scale);
}

static void disc(int cx, int cy, int r, uint32_t c) {
    for (int dy = -r; dy <= r; dy++)
        for (int dx = -r; dx <= r; dx++)
            if (dx * dx + dy * dy <= r * r) fill(cx + dx, cy + dy, 1, 1, c);
}

static void two_digits(char *p, int n) { p[0] = (char)('0' + n / 10 % 10); p[1] = (char)('0' + n % 10); }

/* ---------------- windows ---------------- */

enum { ABOUT, PAINT, CLOCK, NOTES, NWIN };

struct window {
    const char *title;
    int x, y, w, h;
    int open;
};
static struct window win[NWIN] = {
    [ABOUT] = { "About",  30,  40, 350, 190, 1 },
    [PAINT] = { "Paint", 400,  60, 360, 290, 1 },
    [CLOCK] = { "Clock",  70, 270, 260, 190, 1 },
    [NOTES] = { "Notes", 360, 370, 340, 160, 1 },
};
static int order[NWIN] = { ABOUT, CLOCK, NOTES, PAINT };   /* bottom ... top */

/* the inside of a window, below the title bar */
static int cx(int i) { return win[i].x + 2; }
static int cy(int i) { return win[i].y + TITLE_H + 2; }
static int cw(int i) { return win[i].w - 4; }
static int ch(int i) { return win[i].h - TITLE_H - 4; }

static int top(void) { return order[NWIN - 1]; }

static void raise(int i) {
    int k = 0;
    while (order[k] != i) k++;
    for (; k < NWIN - 1; k++) order[k] = order[k + 1];
    order[NWIN - 1] = i;
    win[i].open = 1;
}

/* closed windows go to the bottom, so the next one down gets the focus */
static void close_window(int i) {
    int k = 0;
    while (order[k] != i) k++;
    for (; k > 0; k--) order[k] = order[k - 1];
    order[0] = i;
    win[i].open = 0;
}

static int inside(int px, int py, int x, int y, int w, int h) {
    return px >= x && py >= y && px < x + w && py < y + h;
}

/* the topmost open window under a point, -1 = none */
static int window_at(int px, int py) {
    for (int k = NWIN - 1; k >= 0; k--) {
        int i = order[k];
        if (win[i].open && inside(px, py, win[i].x, win[i].y, win[i].w, win[i].h)) return i;
    }
    return -1;
}

/* ---------------- the four applications ---------------- */

#define CANVAS_W 340
#define CANVAS_H 230
static uint32_t *canvas;                         /* Paint's picture */
static const uint32_t palette[8] = {
    RGB(0, 0, 0), RGB(220, 40, 40), RGB(40, 170, 60), RGB(40, 90, 220),
    RGB(240, 200, 30), RGB(160, 60, 200), RGB(250, 130, 30), RGB(255, 255, 255),
};
static int brush;                                /* index into palette */

static int canvas_x(void) { return cx(PAINT) + 8; }
static int canvas_y(void) { return cy(PAINT) + 28; }

static void paint_dot(int px, int py) {
    for (int dy = -2; dy <= 2; dy++)
        for (int dx = -2; dx <= 2; dx++) {
            int x = px + dx, y = py + dy;
            if (x >= 0 && y >= 0 && x < CANVAS_W && y < CANVAS_H && dx * dx + dy * dy <= 5)
                canvas[y * CANVAS_W + x] = palette[brush];
        }
}

/* draw a line of dots from the last mouse position, so fast strokes have no gaps */
static void paint_line(int x0, int y0, int x1, int y1) {
    int dx = x1 - x0, dy = y1 - y0;
    int steps = (dx < 0 ? -dx : dx) > (dy < 0 ? -dy : dy) ? (dx < 0 ? -dx : dx) : (dy < 0 ? -dy : dy);
    if (steps == 0) { paint_dot(x0, y0); return; }
    for (int s = 0; s <= steps; s++) paint_dot(x0 + dx * s / steps, y0 + dy * s / steps);
}

static void canvas_clear(void) { for (int i = 0; i < CANVAS_W * CANVAS_H; i++) canvas[i] = RGB(255, 255, 255); }

static void draw_paint(void) {
    int x = cx(PAINT), y = cy(PAINT);
    for (int i = 0; i < 8; i++) {
        fill(x + 8 + i * 24, y + 5, 20, 18, palette[i]);
        frame(x + 8 + i * 24, y + 5, 20, 18, i == brush ? RGB(0, 0, 0) : RGB(150, 150, 150));
        if (i == brush) frame(x + 7 + i * 24, y + 4, 22, 20, RGB(0, 0, 0));
    }
    text(x + 210, y + 6, "right: clear", RGB(90, 90, 90), 1);
    for (int j = 0; j < CANVAS_H; j++) {
        int sy = canvas_y() + j;
        if (sy < 0 || sy >= H) continue;
        for (int i = 0; i < CANVAS_W; i++) {
            int sx = canvas_x() + i;
            if (sx >= 0 && sx < W) back[sy * W + sx] = canvas[j * CANVAS_W + i];
        }
    }
    frame(canvas_x() - 1, canvas_y() - 1, CANVAS_W + 2, CANVAS_H + 2, RGB(120, 120, 120));
}

static char notes[600] = "Click here and type.\n";
static int notes_len = 21;

static void draw_notes(void) {
    int cols = (cw(NOTES) - 12) / 8, rows = (ch(NOTES) - 8) / 16;
    int col = 0, row = 0;
    for (int i = 0; i <= notes_len && row < rows; i++) {
        if (i == notes_len) {                    /* the text cursor */
            if (top() == NOTES && sys_uptime() / 50 % 2 == 0)
                fill(cx(NOTES) + 6 + col * 8, cy(NOTES) + 4 + row * 16 + 13, 8, 2, RGB(0, 0, 0));
            break;
        }
        if (notes[i] == '\n') { col = 0; row++; continue; }
        glyph(cx(NOTES) + 6 + col * 8, cy(NOTES) + 4 + row * 16, (unsigned char)notes[i], RGB(20, 20, 20), 1);
        if (++col == cols) { col = 0; row++; }
    }
}

static void notes_key(int c) {
    if (c == '\b') { if (notes_len > 0) notes_len--; return; }
    if ((c == '\n' || (c >= ' ' && c < 127)) && notes_len < (int)sizeof notes - 1) notes[notes_len++] = (char)c;
}

static int ball_x = 30, ball_y = 30, ball_dx = 3, ball_dy = 2;

static void draw_clock(void) {
    uint32_t s = sys_uptime() / 100;
    char t[9] = "00:00:00";
    two_digits(t, (int)(s / 3600)); two_digits(t + 3, (int)(s / 60 % 60)); two_digits(t + 6, (int)(s % 60));
    text(cx(CLOCK) + (cw(CLOCK) - 8 * 8 * 3) / 2, cy(CLOCK) + 10, t, RGB(30, 60, 120), 3);
    text(cx(CLOCK) + 8, cy(CLOCK) + 62, "uptime  (hh:mm:ss)", RGB(110, 110, 110), 1);
    int bx = cx(CLOCK) + 8, by = cy(CLOCK) + 84, bw = cw(CLOCK) - 16, bh = ch(CLOCK) - 92;
    fill(bx, by, bw, bh, RGB(225, 235, 245));
    disc(bx + ball_x, by + ball_y, 8, RGB(230, 80, 60));
}

static void move_ball(void) {
    int bw = cw(CLOCK) - 16, bh = ch(CLOCK) - 92;
    ball_x += ball_dx; ball_y += ball_dy;
    if (ball_x < 8 || ball_x > bw - 9) { ball_dx = -ball_dx; ball_x += 2 * ball_dx; }
    if (ball_y < 8 || ball_y > bh - 9) { ball_dy = -ball_dy; ball_y += 2 * ball_dy; }
}

static void draw_about(void) {
    static const char *lines[] = {
        "JahidOS desktop",
        "",
        "A user program in ring 3. The kernel",
        "mapped the video memory into it; the",
        "mouse comes from a PS/2 driver (IRQ 12).",
        "",
        "Drag title bars, click [x] to close,",
        "reopen from the taskbar. Esc = exit.",
    };
    for (int i = 0; i < 8; i++)
        text(cx(ABOUT) + 10, cy(ABOUT) + 8 + i * 18, lines[i], i == 0 ? RGB(30, 60, 120) : RGB(30, 30, 30), 1);
}

static void draw_window(int i) {
    struct window *w = &win[i];
    int focused = (i == top());
    fill(w->x + 4, w->y + 4, w->w, w->h, RGB(20, 40, 50));           /* shadow */
    fill(w->x, w->y, w->w, w->h, RGB(240, 240, 236));
    frame(w->x, w->y, w->w, w->h, RGB(60, 60, 60));
    fill(w->x + 1, w->y + 1, w->w - 2, TITLE_H, focused ? RGB(40, 90, 170) : RGB(130, 140, 150));
    text(w->x + 8, w->y + 3, w->title, RGB(255, 255, 255), 1);
    fill(w->x + w->w - 20, w->y + 3, 16, 16, focused ? RGB(210, 70, 60) : RGB(160, 160, 160));
    glyph(w->x + w->w - 16, w->y + 3, 'x', RGB(255, 255, 255), 1);
    switch (i) {
    case ABOUT: draw_about(); break;
    case PAINT: draw_paint(); break;
    case CLOCK: draw_clock(); break;
    case NOTES: draw_notes(); break;
    }
}

/* ---------------- taskbar and pointer ---------------- */

static int button_x(int i) { return 110 + i * 90; }
#define EXIT_X (W - 70)

static void draw_taskbar(void) {
    fill(0, H - BAR_H, W, BAR_H, RGB(30, 34, 42));
    fill(0, H - BAR_H, W, 1, RGB(90, 100, 120));
    text(10, H - BAR_H + 6, "JahidOS", RGB(120, 200, 255), 1);
    for (int i = 0; i < NWIN; i++) {
        uint32_t c = !win[i].open ? RGB(50, 54, 62) : i == top() ? RGB(40, 90, 170) : RGB(70, 76, 90);
        fill(button_x(i), H - BAR_H + 4, 84, BAR_H - 8, c);
        text(button_x(i) + 8, H - BAR_H + 6, win[i].title, win[i].open ? RGB(255, 255, 255) : RGB(140, 140, 140), 1);
    }
    fill(EXIT_X, H - BAR_H + 4, 60, BAR_H - 8, RGB(170, 50, 45));
    text(EXIT_X + 14, H - BAR_H + 6, "Exit", RGB(255, 255, 255), 1);
    uint32_t s = sys_uptime() / 100;
    char t[6] = "00:00";
    two_digits(t, (int)(s / 3600 % 100)); two_digits(t + 3, (int)(s / 60 % 60));
    text(EXIT_X - 60, H - BAR_H + 6, t, RGB(200, 200, 200), 1);
}

/* An arrow, 1 = black outline, 2 = white inside */
static const char *arrow[] = {
    "1", "11", "121", "1221", "12221", "122221", "1222221", "12222221", "122222221",
    "1222222221", "12222211111", "1221221", "121 1221", "11  1221", "1    1221", "     1221", "      11",
};

static void draw_pointer(int x, int y) {
    for (int j = 0; j < 17; j++)
        for (int i = 0; arrow[j][i]; i++)
            if (arrow[j][i] != ' ')
                fill(x + i, y + j, 1, 1, arrow[j][i] == '1' ? RGB(0, 0, 0) : RGB(255, 255, 255));
}

static void make_wallpaper(void) {
    for (int y = 0; y < H; y++) {
        uint32_t c = RGB(20 + y * 30 / H, 70 + y * 60 / H, 100 + y * 50 / H);
        for (int x = 0; x < W; x++) wallpaper[y * W + x] = c;
    }
    uint32_t *keep = back;                   /* draw the big title into the wallpaper itself */
    back = wallpaper;
    text(W / 2 - 7 * 8 * 4 / 2, H / 2 - 32, "JahidOS", RGB(60, 120, 150), 4);
    back = keep;
}

/* ---------------- main loop ---------------- */

int main(int argc, char **argv) {
    (void)argc; (void)argv;
    back = malloc(W * H * 4);
    wallpaper = malloc(W * H * 4);
    canvas = malloc(CANVAS_W * CANVAS_H * 4);
    if (!back || !wallpaper || !canvas) { print("desktop: out of memory\n"); return 1; }

    int32_t r = sys_gfx_open(W, H, &gi);
    if (r < 0) { print("desktop: "); print(strerror(r)); print("\n"); return 1; }
    screen = (uint32_t *)gi.pixels;
    make_wallpaper();
    canvas_clear();

    struct mouseinfo m, old = { 0, 0, 0 };
    int drag = -1, drag_dx = 0, drag_dy = 0;     /* window being moved, grab offset */
    int painting = 0, frames = 0;
    for (;;) {
        sys_mouse(&m);
        int pressed = (m.buttons & ~old.buttons), held = m.buttons;

        /* ---- keyboard ---- */
        int key;
        int quit = 0;
        while ((key = sys_getkey()) != 0) {
            if (key == 27) quit = 1;                          /* Esc */
            else if (top() == NOTES && win[NOTES].open) notes_key(key);
        }
        if (quit) break;

        /* ---- mouse buttons ---- */
        if (pressed & BUTTON_LEFT) {
            if (m.y >= H - BAR_H) {                           /* the taskbar */
                if (inside(m.x, m.y, EXIT_X, H - BAR_H, 60, BAR_H)) break;
                for (int i = 0; i < NWIN; i++)
                    if (inside(m.x, m.y, button_x(i), H - BAR_H, 84, BAR_H)) raise(i);
            } else {
                int i = window_at(m.x, m.y);
                if (i >= 0) {
                    raise(i);
                    if (inside(m.x, m.y, win[i].x + win[i].w - 20, win[i].y + 3, 16, 16)) {
                        close_window(i);                      /* [x] */
                    } else if (m.y < win[i].y + TITLE_H) {
                        drag = i; drag_dx = m.x - win[i].x; drag_dy = m.y - win[i].y;
                    } else if (i == PAINT) {
                        for (int c = 0; c < 8; c++)
                            if (inside(m.x, m.y, cx(PAINT) + 8 + c * 24, cy(PAINT) + 5, 20, 18)) brush = c;
                        painting = inside(m.x, m.y, canvas_x(), canvas_y(), CANVAS_W, CANVAS_H);
                    }
                }
            }
        }
        if ((pressed & BUTTON_RIGHT) && window_at(m.x, m.y) == PAINT) canvas_clear();
        if (!(held & BUTTON_LEFT)) { drag = -1; painting = 0; }

        if (drag >= 0) {                                      /* keep the title bar reachable */
            int nx = m.x - drag_dx, ny = m.y - drag_dy;
            if (ny < 0) ny = 0;
            if (ny > H - BAR_H - TITLE_H) ny = H - BAR_H - TITLE_H;
            win[drag].x = nx;
            win[drag].y = ny;
        }
        if (painting && top() == PAINT)
            paint_line(old.x - canvas_x(), old.y - canvas_y(), m.x - canvas_x(), m.y - canvas_y());
        old = m;

        /* ---- draw the frame and show it ---- */
        if (win[CLOCK].open) move_ball();
        copy32(back, wallpaper, W * H);
        for (int k = 0; k < NWIN; k++)
            if (win[order[k]].open) draw_window(order[k]);
        draw_taskbar();
        draw_pointer(m.x, m.y);
        for (int y = 0; y < H; y++)
            copy32((uint32_t *)((uint8_t *)screen + y * gi.pitch), back + y * W, W);
        frames++;
        sys_sleep(20);
    }

    sys_gfx_close();
    print("desktop: closed after "); print_num(frames); print(" frames\n");
    return 0;
}
