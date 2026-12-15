/*
 * Mach Operating System
 * Copyright (c) 1992,1991,1990,1989 Carnegie Mellon University
 * All Rights Reserved.
 *
 * Permission to use, copy, modify and distribute this software and its
 * documentation is hereby granted, provided that both the copyright
 * notice and this permission notice appear in all copies of the
 * software, derivative works or modified versions, and any portions
 * thereof, and that both notices appear in supporting documentation.
 *
 * CARNEGIE MELLON ALLOWS FREE USE OF THIS SOFTWARE IN ITS "AS IS"
 * CONDITION.  CARNEGIE MELLON DISCLAIMS ANY LIABILITY OF ANY KIND FOR
 * ANY DAMAGES WHATSOEVER RESULTING FROM THE USE OF THIS SOFTWARE.
 *
 * Carnegie Mellon requests users of this software to return to
 *
 *  Software Distribution Coordinator  or  Software.Distribution@CS.CMU.EDU
 *  School of Computer Science
 *  Carnegie Mellon University
 *  Pittsburgh PA 15213-3890
 *
 * any improvements or extensions that they make and grant Carnegie Mellon
 * the rights to redistribute these changes.
 */
/* AMD64 adaptation of the original test-and-test-and-set spin lock. */
#include "cthreads.h"

void spin_lock_solid(spin_lock_t *lock)
{
    while (__atomic_load_n(lock, __ATOMIC_RELAXED) || !spin_try_lock(lock))
        cthread_yield();
}

struct cthread_waiter {
    struct cthread_waiter *next;
    unsigned int ready;
};

void condition_init(condition_t c) { *c = (struct condition)CONDITION_INITIALIZER; }

void condition_wait(condition_t c, mutex_t mutex)
{
    struct cthread_waiter waiter = {0};
    spin_lock(&c->lock);
    if (c->tail) c->tail->next = &waiter;
    else c->head = &waiter;
    c->tail = &waiter;
    spin_unlock(&c->lock);
    mutex_unlock(mutex);
    while (!__atomic_load_n(&waiter.ready, __ATOMIC_ACQUIRE)) cthread_yield();
    mutex_lock(mutex);
}

void condition_signal(condition_t c)
{
    spin_lock(&c->lock);
    struct cthread_waiter *w = c->head;
    if (w) {
        c->head = w->next;
        if (!c->head) c->tail = 0;
        __atomic_store_n(&w->ready, 1, __ATOMIC_RELEASE);
    }
    spin_unlock(&c->lock);
}

void condition_broadcast(condition_t c)
{
    spin_lock(&c->lock);
    while (c->head) {
        struct cthread_waiter *w = c->head;
        c->head = w->next;
        __atomic_store_n(&w->ready, 1, __ATOMIC_RELEASE);
    }
    c->tail = 0;
    spin_unlock(&c->lock);
}
