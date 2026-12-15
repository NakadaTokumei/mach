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
/* LP64 port of Eric Cooper's (CMU, July 1988) C Threads bucket allocator.
 * Keep the original user/threads/malloc.c for the historical cproc backend.
 * Small pages stay in the bucket cache; large allocations return to Mach VM.
 */
#include "../mach_sa.h"
#include <mach.h>
#include <stdint.h>

union header {
    union header *next;
    struct { size_t requested, extent; } used;
    max_align_t align;
};
#define MIN_BLOCK 64UL
#define NBUCKETS 7
#define MAX_BLOCK (MIN_BLOCK << (NBUCKETS - 1))
_Static_assert(sizeof(union header) < MIN_BLOCK, "bucket header fits");
_Static_assert(MIN_BLOCK % _Alignof(union header) == 0, "bucket alignment");
struct bucket { unsigned int lock; union header *head; };
static struct bucket buckets[NBUCKETS];

static void lock(struct bucket *b)
{
    while (__atomic_exchange_n(&b->lock, 1, __ATOMIC_ACQUIRE))
        while (__atomic_load_n(&b->lock, __ATOMIC_RELAXED)) __asm__ volatile("pause");
}
static void unlock(struct bucket *b) { __atomic_store_n(&b->lock, 0, __ATOMIC_RELEASE); }
static unsigned bucket_index(size_t extent)
{
    unsigned i = 0;
    for (size_t n = MIN_BLOCK; n < extent; n <<= 1) ++i;
    return i;
}
void *malloc(size_t size)
{
    if (!size) size = 1;
    if (size > SIZE_MAX - sizeof(union header) || !MACH_PORT_VALID(mach_task_self()) ||
        vm_page_size < MAX_BLOCK || (vm_page_size & (vm_page_size - 1))) return 0;
    size_t needed = size + sizeof(union header), extent = MIN_BLOCK;
    union header *h;
    if (needed > MAX_BLOCK) {
        if (needed > SIZE_MAX - (vm_page_size - 1)) return 0;
        extent = (needed + vm_page_size - 1) & ~(vm_page_size - 1);
        vm_offset_t where = 0;
        if (vm_allocate(mach_task_self(), &where, extent, TRUE)) return 0;
        h = (union header *)where;
        /* Zero extent denotes a large VM mapping, size recomputes its length. */
        h->used.extent = 0;
    } else {
        unsigned i = bucket_index(needed);
        extent <<= i;
        struct bucket *b = &buckets[i];
        lock(b);
        h = b->head;
        if (h) b->head = h->next;
        unlock(b);
        if (!h) {
            vm_offset_t where = 0;
            if (vm_allocate(mach_task_self(), &where, vm_page_size, TRUE)) return 0;
            h = (union header *)where;
            /* No IPC while a bucket lock is held. Concurrent refill is safe. */
            lock(b);
            for (size_t off = extent; off < vm_page_size; off += extent) {
                union header *spare = (union header *)(where + off);
                spare->next = b->head;
                b->head = spare;
            }
            unlock(b);
        }
        h->used.extent = extent;
    }
    h->used.requested = size;
    return h + 1;
}
void free(void *ptr)
{
    if (!ptr) return;
    union header *h = (union header *)ptr - 1;
    if (!h->used.extent) {
        size_t extent = (h->used.requested + sizeof(*h) + vm_page_size - 1) & ~(vm_page_size - 1);
        (void)vm_deallocate(mach_task_self(), (vm_offset_t)h, extent);
        return;
    }
    struct bucket *b = &buckets[bucket_index(h->used.extent)];
    lock(b);
    h->next = b->head;
    b->head = h;
    unlock(b);
}
void *calloc(size_t count, size_t size)
{
    if (size && count > SIZE_MAX / size) return 0;
    size_t total = count * size;
    void *p = malloc(total);
    if (p) memset(p, 0, total);
    return p;
}
void *realloc(void *ptr, size_t size)
{
    if (!ptr) return malloc(size);
    if (!size) { free(ptr); return 0; }
    union header *h = (union header *)ptr - 1;
    size_t old = h->used.requested;
    if (h->used.extent && size <= h->used.extent - sizeof(*h)) {
        h->used.requested = size;
        return ptr;
    }
    void *p = malloc(size);
    if (p) { memcpy(p, ptr, old < size ? old : size); free(ptr); }
    return p;
}
