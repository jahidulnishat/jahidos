/* sync.c - mutexes and semaphores.
 *
 * Both are built on wait channels (task_wait_on / task_wake_all): a task
 * that cannot continue blocks with the lock's address as its channel,
 * and whoever releases the lock wakes everyone waiting on that address.
 * The woken tasks check again (one of them wins, the others wait again).
 *
 * Interrupts are off while we test-and-set, so on our single CPU nothing
 * can sneak in between "is it free?" and "it's mine now".
 *
 * The mutexes are "robust": if the owner was killed, the next locker gets it.
 */
#include "kernel/sync.h"
#include "kernel/task.h"
#include "kernel/panic.h"
#include "arch/irq.h"

void mutex_lock(struct mutex *m) {
    uint32_t flags = irq_save();
    struct task *me = task_current();
    if (me && m->locked && m->owner == me->id)
        panic("mutex_lock: task locks a mutex it already holds (deadlock)");
    /* A task killed while holding the lock (e.g. a kernel thread stopped with `kill`
     * in the middle of SYS_WRITE) never unlocks it: then we take it over. */
    while (m->locked && !(m->owner >= 0 && !task_alive(m->owner))) {
        if (!me) panic("mutex_lock: contended before multitasking started");
        task_wait_on(m);
    }
    m->locked = 1;
    m->owner = me ? me->id : -1;
    irq_restore(flags);
}

int mutex_trylock(struct mutex *m) {
    uint32_t flags = irq_save();
    int got = !m->locked;
    if (got) { m->locked = 1; m->owner = task_current() ? task_current()->id : -1; }
    irq_restore(flags);
    return got;
}

void mutex_unlock(struct mutex *m) {
    uint32_t flags = irq_save();
    m->locked = 0;
    m->owner = -1;
    task_wake_all(m);
    irq_restore(flags);
}

void sem_wait(struct semaphore *s) {
    uint32_t flags = irq_save();
    while (s->count == 0) task_wait_on(s);
    s->count--;
    irq_restore(flags);
}

void sem_post(struct semaphore *s) {
    uint32_t flags = irq_save();
    s->count++;
    task_wake_all(s);
    irq_restore(flags);
}
