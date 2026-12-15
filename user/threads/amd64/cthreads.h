#ifndef MACH_AMD64_CTHREADS_H
#define MACH_AMD64_CTHREADS_H

#include <mach/mach_types.h>

/* Freestanding AMD64 1:1 subset of the historical C Threads API.
 * Handles are joinable and consumed by a successful join. */
typedef void *(*cthread_fn_t)(void *);
typedef struct cthread *cthread_t;
#define NO_CTHREAD ((cthread_t)0)

vm_offset_t cthread_init(void);
cthread_t cthread_self(void);
cthread_t cthread_fork(cthread_fn_t func, void *arg);
void *cthread_join(cthread_t thread);
kern_return_t cthread_join_result(cthread_t thread, void **result);
_Noreturn void cthread_exit(void *result);
void cthread_yield(void);
void cthread_set_name(cthread_t thread, const char *name);
const char *cthread_name(cthread_t thread);
void cthread_set_data(cthread_t thread, void *data);
void *cthread_data(cthread_t thread);

typedef unsigned int spin_lock_t;
#define SPIN_LOCK_INITIALIZER 0
void spin_lock_solid(spin_lock_t *lock);
static inline int spin_try_lock(spin_lock_t *lock)
{
    return !__atomic_exchange_n(lock, 1, __ATOMIC_ACQUIRE);
}
static inline void spin_lock(spin_lock_t *lock)
{
    if (!spin_try_lock(lock)) spin_lock_solid(lock);
}
static inline void spin_unlock(spin_lock_t *lock)
{
    __atomic_store_n(lock, 0, __ATOMIC_RELEASE);
}

typedef struct mutex { spin_lock_t lock; } *mutex_t;
#define MUTEX_INITIALIZER { SPIN_LOCK_INITIALIZER }
static inline void mutex_init(mutex_t mutex) { mutex->lock = 0; }
static inline void mutex_lock(mutex_t mutex) { spin_lock(&mutex->lock); }
static inline int mutex_try_lock(mutex_t mutex) { return spin_try_lock(&mutex->lock); }
static inline void mutex_unlock(mutex_t mutex) { spin_unlock(&mutex->lock); }

struct cthread_waiter;
typedef struct condition {
    spin_lock_t lock;
    struct cthread_waiter *head, *tail;
} *condition_t;
#define CONDITION_INITIALIZER { 0, 0, 0 }
void condition_init(condition_t condition);
void condition_wait(condition_t condition, mutex_t mutex);
void condition_signal(condition_t condition);
void condition_broadcast(condition_t condition);

#endif
