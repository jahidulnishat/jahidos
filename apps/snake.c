/* snake.c - Snake in VGA text mode.
 *
 * Board: rows 3-23, columns 1-78, with a border around it. Row 1 shows
 * the score, row 0 is still the status bar with the clock.
 * The snake moves one cell every few timer ticks; eating food makes it
 * longer and faster. Hitting a wall or yourself ends the game.
 * Keys: arrows or WASD to steer, P to pause, Q or Esc to quit.
 */
#include <stdint.h>
#include "apps/snake.h"
#include "drivers/vga.h"
#include "drivers/keyboard.h"
#include "drivers/timer.h"
#include "mm/heap.h"
#include "lib/kprintf.h"
#include "lib/string.h"
#include "kernel/task.h"

/* Board limits (inside the border) */
#define LEFT    1
#define RIGHT   78
#define TOP     3
#define BOTTOM  23
#define MAX_LEN ((RIGHT - LEFT + 1) * (BOTTOM - TOP + 1))

/* CP437 characters built into the VGA font */
#define CH_BLOCK 0xDB
#define CH_FOOD  0x04          /* diamond */
#define CH_HORIZ 0xCD
#define CH_VERT  0xBA
#define CH_TL    0xC9
#define CH_TR    0xBB
#define CH_BL    0xC8
#define CH_BR    0xBC

#define C_BG     BLACK
#define C_HEAD   VGA_COLOR(YELLOW, C_BG)
#define C_BODY   VGA_COLOR(LIGHT_GREEN, C_BG)
#define C_FOOD   VGA_COLOR(LIGHT_RED, C_BG)
#define C_WALL   VGA_COLOR(LIGHT_BLUE, C_BG)
#define C_TEXT   VGA_COLOR(WHITE, C_BG)
#define C_EMPTY  VGA_COLOR(LIGHT_GREY, C_BG)

struct point { uint8_t x, y; };

enum dir { UP, DOWN, LEFT_D, RIGHT_D };
static const int dx[4] = { 0, 0, -1, 1 };
static const int dy[4] = { -1, 1, 0, 0 };

static struct point *body;     /* body[0] is the head (kmalloc'ed) */
static int length, score;
static int best;               /* best score since boot */
static struct point food;
static uint32_t rng;

/* xorshift: a tiny pseudo random number generator */
static uint32_t rand_next(void) {
    rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
    return rng;
}

static void put(struct point p, uint8_t ch, uint8_t color) { vga_put_at(p.x, p.y, (char)ch, color); }

static int on_snake(int x, int y, int upto) {
    for (int i = 0; i < upto; i++) if (body[i].x == x && body[i].y == y) return 1;
    return 0;
}

static void place_food(void) {
    do {
        food.x = LEFT + rand_next() % (RIGHT - LEFT + 1);
        food.y = TOP + rand_next() % (BOTTOM - TOP + 1);
    } while (on_snake(food.x, food.y, length));
    put(food, CH_FOOD, C_FOOD);
}

static void draw_score(int paused) {
    char buf[VGA_WIDTH + 1];
    ksnprintf(buf, sizeof buf, " SNAKE   Score: %-5d Best: %-5d   %-40s", score, best,
              paused ? "** PAUSED ** press P to continue" : "Arrows/WASD move, P pause, Q quit");
    vga_write_at(0, 1, buf, paused ? VGA_COLOR(YELLOW, C_BG) : C_TEXT);
}

static void draw_board(void) {
    vga_set_color(LIGHT_GREY, C_BG);
    vga_clear();
    for (int x = LEFT; x <= RIGHT; x++) {
        vga_put_at(x, TOP - 1, (char)CH_HORIZ, C_WALL);
        vga_put_at(x, BOTTOM + 1, (char)CH_HORIZ, C_WALL);
    }
    for (int y = TOP; y <= BOTTOM; y++) {
        vga_put_at(LEFT - 1, y, (char)CH_VERT, C_WALL);
        vga_put_at(RIGHT + 1, y, (char)CH_VERT, C_WALL);
    }
    vga_put_at(LEFT - 1,  TOP - 1,    (char)CH_TL, C_WALL);
    vga_put_at(RIGHT + 1, TOP - 1,    (char)CH_TR, C_WALL);
    vga_put_at(LEFT - 1,  BOTTOM + 1, (char)CH_BL, C_WALL);
    vga_put_at(RIGHT + 1, BOTTOM + 1, (char)CH_BR, C_WALL);
    draw_score(0);
}

/* Map a key to a direction, or -1 */
static int key_to_dir(int k) {
    switch (k) {
    case KEY_UP:    case 'w': case 'W': return UP;
    case KEY_DOWN:  case 's': case 'S': return DOWN;
    case KEY_LEFT:  case 'a': case 'A': return LEFT_D;
    case KEY_RIGHT: case 'd': case 'D': return RIGHT_D;
    }
    return -1;
}

/* Ticks between moves: starts slow, speeds up as you eat.
 * Text cells are about twice as tall as wide, so vertical moves wait
 * a bit longer to make the speed look the same in both directions. */
static uint32_t move_delay(int dir) {
    int d = 12 - score / 3;
    if (d < 4) d = 4;
    return (dir == UP || dir == DOWN) ? d * 3 / 2 : d;
}

static void message_box(const char *line1, const char *line2, const char *line3) {
    int w = 44, x0 = (VGA_WIDTH - w) / 2, y0 = 10;
    uint8_t c = VGA_COLOR(WHITE, RED);
    for (int y = y0; y < y0 + 6; y++)
        for (int x = x0; x < x0 + w; x++) vga_put_at(x, y, ' ', c);
    vga_write_at(x0 + (w - (int)strlen(line1)) / 2, y0 + 1, line1, VGA_COLOR(YELLOW, RED));
    vga_write_at(x0 + (w - (int)strlen(line2)) / 2, y0 + 3, line2, c);
    vga_write_at(x0 + (w - (int)strlen(line3)) / 2, y0 + 4, line3, c);
}

void snake_run(void) {
    body = kmalloc(MAX_LEN * sizeof(struct point));
    if (!body) { kprintf("snake: out of memory\n"); return; }

    rng = timer_ticks() * 2654435761u | 1;     /* seed from the clock */
    vga_cursor_visible(0);
    draw_board();

    /* start: 4 cells long in the middle, moving right */
    length = 4; score = 0;
    for (int i = 0; i < length; i++) {
        body[i].x = 40 - i; body[i].y = 13;
        put(body[i], CH_BLOCK, i ? C_BODY : C_HEAD);
    }
    draw_score(0);
    place_food();

    int dir = RIGHT_D;
    int queued[2], nqueued = 0;              /* remember up to 2 quick turns */
    int quit = 0, dead = 0, paused = 0;
    uint32_t next_move = timer_ticks() + move_delay(dir);
    kbd_flush();

    while (!quit && !dead) {
        /* 1. read keys until it is time for the next move */
        int k;
        while ((k = kbd_poll()) >= 0) {
            if (k == 'q' || k == 'Q' || k == KEY_ESC) { quit = 1; break; }
            if (k == 'p' || k == 'P') {
                paused = !paused;
                draw_score(paused);
                continue;
            }
            int d = key_to_dir(k);
            int last = nqueued ? queued[nqueued - 1] : dir;
            /* ignore turning straight back into yourself, and repeats */
            int reverse = d >= 0 && dx[d] == -dx[last] && dy[d] == -dy[last];
            if (d >= 0 && d != last && !reverse && nqueued < 2)
                queued[nqueued++] = d;
        }
        if (quit) break;
        if (paused || (int32_t)(timer_ticks() - next_move) < 0) {
            task_yield();                    /* let other tasks run until the next tick */
            if (paused) next_move = timer_ticks() + move_delay(dir);
            continue;
        }

        /* 2. move */
        if (nqueued) { dir = queued[0]; queued[0] = queued[1]; nqueued--; }
        int nx = body[0].x + dx[dir], ny = body[0].y + dy[dir];
        int grow = (nx == food.x && ny == food.y);

        /* hit a wall, or yourself? (the tail moves away, unless we grow) */
        if (nx < LEFT || nx > RIGHT || ny < TOP || ny > BOTTOM ||
            on_snake(nx, ny, grow ? length : length - 1)) {
            dead = 1;
            break;
        }

        if (grow) { length++; score++; if (score > best) best = score; draw_score(0); }
        else       put(body[length - 1], ' ', C_EMPTY);       /* erase the old tail */

        for (int i = length - 1; i > 0; i--) body[i] = body[i - 1];
        body[0].x = nx; body[0].y = ny;
        put(body[1], CH_BLOCK, C_BODY);
        put(body[0], CH_BLOCK, C_HEAD);

        if (length == MAX_LEN) { dead = 1; break; }            /* board full: you win */
        if (grow) place_food();
        next_move = timer_ticks() + move_delay(dir);
    }

    if (dead) {
        char line[48];
        ksnprintf(line, sizeof line, "Score: %d    Best: %d", score, best);
        message_box(length == MAX_LEN ? "YOU WIN!" : "G A M E   O V E R", line,
                    "Press any key to return to the shell");
        timer_sleep_ms(700);                 /* don't let a late arrow key skip this */
        kbd_flush();
        kbd_getchar();
    }

    kfree(body);
    body = 0;
    vga_cursor_visible(1);
}
