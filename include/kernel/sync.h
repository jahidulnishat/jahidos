/* sync.h - mutexes and semaphores for kernel tasks */
#ifndef KERNEL_SYNC_H
#define KERNEL_SYNC_H

/* A mutex: only one task at a time may hold it. Others wait (blocked,
 * using no CPU) until it is unlocked. Not recursive. */
struct mutex {
    volatile int locked;
    int owner;                         /* task id of the holder, -1 if free */
    const char *name;
};
#define MUTEX_INIT(n) { 0, -1, n }

void mutex_lock(struct mutex *m);
void mutex_unlock(struct mutex *m);
int  mutex_trylock(struct mutex *m);  /* 1 = got it, 0 = someone else has it */

/* A counting semaphore: wait() takes one unit (blocks at 0), post() adds one */
struct semaphore {
    volatile int count;
};
#define SEMAPHORE_INIT(n) { n }

void sem_wait(struct semaphore *s);
void sem_post(struct semaphore *s);

#endif
