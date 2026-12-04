/* synctest.c - the `synctest` command: mutexes and semaphores in action.
 *
 * Test 1, a race: two tasks each add 1 to a shared counter 50 times, by
 * reading it, yielding the CPU (so the other task runs in between, like
 * a timer interrupt at the worst moment) and writing it back. Without a
 * lock, updates get lost. With a mutex around it, the result is exact.
 *
 * Test 2, producer / consumer: one task puts the numbers 1..20 into a
 * 4-slot buffer, another takes them out. Semaphores count free and full
 * slots, a mutex protects the buffer itself.
 */
#include "apps/synctest.h"
#include "kernel/sync.h"
#include "kernel/task.h"
#include "drivers/vga.h"
#include "lib/kprintf.h"

#define ROUNDS 50
#define ITEMS  20
#define SLOTS  4

static volatile int counter;
static int use_lock;
static struct mutex counter_lock = MUTEX_INIT("counter");
static struct semaphore finished = SEMAPHORE_INIT(0);

static void adder(void *arg) {
    (void)arg;
    for (int i = 0; i < ROUNDS; i++) {
        if (use_lock) mutex_lock(&counter_lock);
        int value = counter;          /* read ...                          */
        task_yield();                 /* ... the other task runs here ...  */
        counter = value + 1;          /* ... write back (maybe stale!)     */
        if (use_lock) mutex_unlock(&counter_lock);
    }
    sem_post(&finished);
}

static int race(int lock) {
    counter = 0;
    use_lock = lock;
    task_create("adder", adder, 0, 0);
    task_create("adder", adder, 0, 0);
    sem_wait(&finished);              /* wait for both tasks */
    sem_wait(&finished);
    return counter;
}

/* ---- producer / consumer ---- */
static int buffer[SLOTS], head, tail;
static struct mutex buffer_lock = MUTEX_INIT("buffer");
static struct semaphore free_slots, full_slots;
static volatile int received_ok;

static void producer(void *arg) {
    (void)arg;
    for (int i = 1; i <= ITEMS; i++) {
        sem_wait(&free_slots);        /* wait for room */
        mutex_lock(&buffer_lock);
        buffer[head] = i; head = (head + 1) % SLOTS;
        mutex_unlock(&buffer_lock);
        sem_post(&full_slots);        /* one more item ready */
    }
    sem_post(&finished);
}

static void consumer(void *arg) {
    (void)arg;
    received_ok = 1;
    for (int i = 1; i <= ITEMS; i++) {
        sem_wait(&full_slots);        /* wait for an item */
        mutex_lock(&buffer_lock);
        int v = buffer[tail]; tail = (tail + 1) % SLOTS;
        mutex_unlock(&buffer_lock);
        sem_post(&free_slots);
        if (v != i) received_ok = 0;
        task_sleep_ms(10);            /* a slow consumer: the producer must wait */
    }
    sem_post(&finished);
}

static void result(int ok, const char *text) {
    vga_set_fg(ok ? LIGHT_GREEN : LIGHT_RED);
    kprintf("  [%s] ", ok ? "pass" : "FAIL");
    vga_set_fg(LIGHT_GREY);
    kprintf("%s\n", text);
}

void synctest_run(void) {
    char line[80];
    kprintf("Test 1: two tasks add 1 to a shared counter, %d times each (expect %d)\n",
            ROUNDS, 2 * ROUNDS);
    int without = race(0);
    ksnprintf(line, sizeof line, "without a lock: %d  (updates were lost - a race!)", without);
    result(without < 2 * ROUNDS, line);
    int with = race(1);
    ksnprintf(line, sizeof line, "with a mutex:   %d", with);
    result(with == 2 * ROUNDS, line);

    kprintf("Test 2: producer -> 4-slot buffer -> slow consumer, %d items\n", ITEMS);
    head = tail = 0;
    free_slots.count = SLOTS;
    full_slots.count = 0;
    task_create("producer", producer, 0, 0);
    task_create("consumer", consumer, 0, 0);
    sem_wait(&finished);
    sem_wait(&finished);
    result(received_ok, "all items arrived, in order, none lost or doubled");
}
