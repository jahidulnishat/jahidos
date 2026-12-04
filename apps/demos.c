/* demos.c - demo tasks for the `spawn` command.
 *
 * Each demo task gets a 12-character "slot" in the middle of the status
 * bar and keeps drawing there while you keep using the shell:
 *   spinner - spins | / - \ and sleeps between frames (sleeping task)
 *   counter - counts tenths of a second (sleeping task)
 *   primes  - searches prime numbers non-stop and NEVER gives up the CPU
 *             on its own: only the timer (preemption) lets others run.
 */
#include <stdint.h>
#include "apps/demos.h"
#include "kernel/task.h"
#include "drivers/vga.h"
#include "lib/kprintf.h"
#include "lib/string.h"

#define SLOTS      4
#define SLOT_WIDTH 12
#define SLOT_X(s)  (15 + (s) * (SLOT_WIDTH + 1))
#define SLOT_COLOR VGA_COLOR(BLUE, LIGHT_GREY)

static int slot_used[SLOTS];

static void draw(int slot, const char *text) {
    char buf[SLOT_WIDTH + 1];
    ksnprintf(buf, sizeof buf, "%-12s", text);
    vga_write_at(SLOT_X(slot), 0, buf, SLOT_COLOR);
}

/* on_exit: called when the task is killed. Clears its slot. */
static void free_slot(void *arg) {
    int slot = (int)(uintptr_t)arg;
    for (int i = 0; i < SLOT_WIDTH; i++) vga_put_at(SLOT_X(slot) + i, 0, ' ', VGA_STATUS_COLOR);
    slot_used[slot] = 0;
}

static void spinner(void *arg) {
    int slot = (int)(uintptr_t)arg, id = task_current()->id;
    const char *frames = "|/-\\";
    char buf[SLOT_WIDTH + 1];
    for (uint32_t i = 0;; i++) {
        ksnprintf(buf, sizeof buf, "%d:spin %c", id, frames[i % 4]);
        draw(slot, buf);
        task_sleep_ms(150);
    }
}

static void counter(void *arg) {
    int slot = (int)(uintptr_t)arg, id = task_current()->id;
    char buf[SLOT_WIDTH + 1];
    for (uint32_t n = 0;; n++) {
        ksnprintf(buf, sizeof buf, "%d:cnt %u", id, n);
        draw(slot, buf);
        task_sleep_ms(100);
    }
}

static void primes(void *arg) {
    int slot = (int)(uintptr_t)arg, id = task_current()->id;
    char buf[SLOT_WIDTH + 1];
    uint32_t found = 0;
    for (uint32_t n = 2;; n++) {            /* busy loop: no sleep, no yield */
        int prime = 1;
        for (uint32_t d = 2; d * d <= n; d++) if (n % d == 0) { prime = 0; break; }
        if (prime && ++found % 64 == 0) {
            ksnprintf(buf, sizeof buf, "%d:pr %u", id, found);
            draw(slot, buf);
        }
    }
}

static const struct { const char *name; void (*fn)(void *); } demos[] = {
    { "spinner", spinner }, { "counter", counter }, { "primes", primes },
};

int demo_spawn(const char *name) {
    for (unsigned i = 0; i < sizeof demos / sizeof demos[0]; i++) {
        if (strcmp(name, demos[i].name) != 0) continue;
        for (int s = 0; s < SLOTS; s++) {
            if (slot_used[s]) continue;
            slot_used[s] = 1;
            int id = task_create(demos[i].name, demos[i].fn, (void *)(uintptr_t)s, free_slot);
            if (id < 0) slot_used[s] = 0;
            return id < 0 ? -2 : id;
        }
        return -2;
    }
    return -1;
}

const char *demo_names(void) { return "spinner counter primes"; }
