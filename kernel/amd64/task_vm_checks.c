/* Phase 6.1: real Mach tasks, VM objects and scheduler-driven CR3 switches.
 * The test threads still execute at CPL0. No user-mode fault recovery yet. */
#include <machine/console.h>
#include <machine/mach_pmap.h>
#include <machine/physmem.h>
#include <kern/task.h>
#include <kern/thread.h>
#include <kern/sched_prim.h>
#include <vm/vm_map.h>
#include <vm/vm_kern.h>
#include <vm/vm_page.h>
#include <vm/vm_object.h>
#include <mach/vm_param.h>

extern _Noreturn void amd64_vm_boot_fail(const char *message);
extern boolean_t vm_map_lookup_entry(vm_map_t, vm_offset_t, vm_map_entry_t *);
extern kern_return_t vm_allocate(vm_map_t, vm_offset_t *, vm_size_t, boolean_t);
extern kern_return_t vm_deallocate(vm_map_t, vm_offset_t, vm_size_t);
extern kern_return_t vm_fault(vm_map_t, vm_offset_t, vm_prot_t,
    boolean_t, boolean_t, void (*)(void));

static task_t tasks[2];
static unsigned int stage[2];
static vm_offset_t physical[2], shared_va;
static boolean_t peer_handoff;
static vm_page_t unmapped_page;
static const vm_offset_t test_va = VM_MIN_ADDRESS;
static const uint64_t patterns[2] = {0x12345678abcdef01UL, 0xfedcba9876543210UL};

static void require(int ok, const char *message)
{
    if (!ok)
        amd64_vm_boot_fail(message);
}

static uintptr_t current_root(void)
{
#ifdef AMD64_VM_NATIVE_TEST
    extern uintptr_t amd64_vm_native_current_root(void);
    return amd64_vm_native_current_root();
#else
    uintptr_t root;
    __asm__ volatile("mov %%cr3,%0" : "=r"(root) :: "memory");
    return root;
#endif
}

static void check_active(task_t task)
{
    pmap_t map = vm_map_pmap(task->map);
    require(current_task() == task && amd64_mach_pmap_current() == map &&
        current_root() == map->root, "task / active address space mismatch");
}

static void allocate_page(vm_map_t map, vm_offset_t va)
{
    vm_offset_t addr = va;
    require(vm_allocate(map, &addr, PAGE_SIZE, FALSE) == KERN_SUCCESS &&
        addr == va, "user vm_allocate");
    /* Invoke the original fault resolver explicitly until CPL3 traps exist. */
    require(vm_fault(map, va, VM_PROT_READ | VM_PROT_WRITE,
        FALSE, FALSE, 0) == KERN_SUCCESS, "user anonymous vm_fault");
}

/* The coordinator keeps both task maps alive and IRQs are masked. Look up
 * the actual VM page descriptor to check reclamation independently of zone
 * growth or other allocations performed during task IPC teardown. */
static vm_page_t resident_page(vm_map_t map, vm_offset_t va)
{
    vm_map_entry_t entry;
    vm_map_lock_read(map);
    require(vm_map_lookup_entry(map, va, &entry) && !entry->is_sub_map &&
        entry->object.vm_object, "anonymous map entry");
    vm_object_t object = entry->object.vm_object;
    vm_object_lock(object);
    vm_page_t page = vm_page_lookup(object, entry->offset + va - entry->vme_start);
    require(page && !page->free && page->phys_addr == pmap_extract(vm_map_pmap(map), va),
        "resident VM page descriptor");
    vm_object_unlock(object);
    vm_map_unlock_read(map);
    return page;
}

static void task_worker(unsigned int index)
{
    task_t task = tasks[index];
    pmap_t map = vm_map_pmap(task->map);
    volatile uint64_t *data = (volatile uint64_t *)test_va;
    volatile uint64_t *shared = (volatile uint64_t *)shared_va;
    volatile uint64_t stack_cookie = patterns[index];
    uintptr_t pa;
    unsigned int prot;

    check_active(task);
    require(*shared == 0x1234abcdUL, "shared kernel mapping after CR3 switch");
    allocate_page(task->map, test_va);
    require(*data == 0, "anonymous page zero fill");
    *data = patterns[index];
    require(amd64_pmap_extract(map, test_va, &pa, &prot) &&
        (prot & (AMD64_PMAP_USER | AMD64_PMAP_WRITE)) ==
        (AMD64_PMAP_USER | AMD64_PMAP_WRITE) && !(prot & AMD64_PMAP_EXEC),
        "user leaf permissions (RW/NX)");
    physical[index] = pa;
    require(amd64_physmem_is_vm_owned(pa), "user data physical ownership");
    if (index == 0) {
        allocate_page(task->map, test_va + PAGE_SIZE);
        *(volatile uint64_t *)(test_va + PAGE_SIZE) = 0xaabbccddUL;
    } else {
        require(!pmap_access(map, test_va + PAGE_SIZE), "private VA absent in peer");
    }
    stage[index] = 1;
    thread_wakeup((event_t)&stage[index]);
    assert_wait((event_t)&tasks[index], FALSE);
    thread_block(0);

    check_active(task);
    require(*data == patterns[index] && stack_cookie == patterns[index],
        "private data / stack after cross-task switch");
    require(*shared == 0x5678ef01UL, "shared kernel mapping update");
    if (index == 0) {
        require(*(volatile uint64_t *)(test_va + PAGE_SIZE) == 0xaabbccddUL,
            "second private page");
        unmapped_page = resident_page(task->map, test_va);
        /* The old object can retain the removed page while its adjacent
         * region still exists; the translation must disappear immediately. */
        require(vm_deallocate(task->map, test_va, PAGE_SIZE) == KERN_SUCCESS &&
            !pmap_access(map, test_va), "active user unmap");
        allocate_page(task->map, test_va);
        require(*data == 0, "user remap / stale translation");
        *data = patterns[index];

        /* With the coordinator asleep, hand off directly to the other task. */
        peer_handoff = TRUE;
        thread_wakeup((event_t)&tasks[1]);
        assert_wait((event_t)&tasks[0], FALSE);
        thread_block(0);
        check_active(task);
        require(stage[1] == 2 && *data == patterns[index] &&
            stack_cookie == patterns[index], "direct peer handoff / restore");
    } else {
        require(peer_handoff, "peer task handoff");
        thread_wakeup((event_t)&tasks[0]);
    }
    stage[index] = 2;
    thread_wakeup((event_t)&stage[index]);
    require(thread_terminate(current_thread()) == KERN_SUCCESS, "user-task worker termination");
    thread_halt_self();
    amd64_vm_boot_fail("terminated task worker returned");
}

static void worker0(void) { task_worker(0); }
static void worker1(void) { task_worker(1); }

static void wait_stage(unsigned int index, unsigned int expected)
{
    while (stage[index] != expected) {
        assert_wait((event_t)&stage[index], FALSE);
        thread_block(0);
    }
    check_active(kernel_task);
}

void amd64_task_vm_checks(void)
{
    check_active(kernel_task);
    for (unsigned int i = 0; i < 2; ++i)
        require(task_create(kernel_task, FALSE, &tasks[i]) == KERN_SUCCESS,
            "original task_create");
    pmap_t a = vm_map_pmap(tasks[0]->map);
    pmap_t b = vm_map_pmap(tasks[1]->map);
    require(a && b && a != b && a != kernel_pmap && b != kernel_pmap &&
        a->root != b->root && a->root != kernel_pmap->root && b->root != kernel_pmap->root,
        "distinct task roots");
    require(vm_map_min(tasks[0]->map) == VM_MIN_ADDRESS &&
        vm_map_max(tasks[0]->map) == VM_MAX_ADDRESS, "user map limits");
    amd64_console_puts("Mach task VM: original task_create / independent roots PASS\r\n");

    /* Allocate the shared kernel leaf after the two task roots exist. */
    require(kmem_alloc_wired(kernel_map, &shared_va, PAGE_SIZE) == KERN_SUCCESS,
        "shared kernel test allocation");
    *(volatile uint64_t *)shared_va = 0x1234abcdUL;
    uintptr_t kernel_pa = pmap_extract(kernel_pmap, shared_va), pa;
    unsigned int prot;
    for (unsigned int i = 0; i < 2; ++i) {
        pmap_t map = vm_map_pmap(tasks[i]->map);
        require(amd64_pmap_extract(map, shared_va, &pa, &prot) && pa == kernel_pa &&
            !(prot & AMD64_PMAP_USER), "shared kernel supervisor leaf");
        require(amd64_pmap_extract(map, 0x100000UL, &pa, &prot) &&
            pa == 0x100000UL && !(prot & AMD64_PMAP_USER), "bootstrap supervisor alias");
    }
    kernel_thread(tasks[0], worker0, 0);
    wait_stage(0, 1);
    kernel_thread(tasks[1], worker1, 0);
    wait_stage(1, 1);
    require(physical[0] != physical[1] && !pmap_access(kernel_pmap, test_va) &&
        pmap_resident_count(a) == 2 && pmap_resident_count(b) == 1,
        "private user roots / resident counts");
    require(*(volatile uint64_t *)physical[0] == patterns[0] &&
        *(volatile uint64_t *)physical[1] == patterns[1], "distinct physical contents");
    *(volatile uint64_t *)shared_va = 0x5678ef01UL;
    thread_wakeup((event_t)&tasks[0]);
    wait_stage(0, 2);
    require(stage[1] == 2, "both task workers completed");
    amd64_console_puts("Mach task VM: cross-task switch / isolation / shared kernel PASS\r\n");
    amd64_console_puts("Mach task VM: explicit anonymous fault / active unmap / remap PASS\r\n");

    for (unsigned int i = 0; i < 64 && (tasks[0]->thread_count || tasks[1]->thread_count); ++i)
        thread_block(0);
    require(!tasks[0]->thread_count && !tasks[1]->thread_count, "task worker reaper");
    size_t tables_before = amd64_physmem_free_count();
    vm_page_t pages[] = {
        resident_page(tasks[0]->map, test_va),
        resident_page(tasks[0]->map, test_va + PAGE_SIZE),
        resident_page(tasks[1]->map, test_va),
        unmapped_page
    };
    for (unsigned int i = 0; i < 2; ++i) {
        require(task_terminate(tasks[i]) == KERN_SUCCESS, "original task_terminate");
        task_deallocate(tasks[i]);
        tasks[i] = TASK_NULL;
    }
    require(amd64_physmem_free_count() > tables_before && !a->root && !b->root,
        "task page table reclamation");
    for (unsigned int i = 0; i < sizeof(pages) / sizeof(pages[0]); ++i)
        require(pages[i]->free, "task data page reclamation");
    require(pmap_access(kernel_pmap, shared_va) &&
        *(volatile uint64_t *)shared_va == 0x5678ef01UL, "kernel mapping survives task destroy");
    kmem_free(kernel_map, shared_va, PAGE_SIZE);
    check_active(kernel_task);
    amd64_console_puts("Mach task VM: task termination / data and root reclamation PASS\r\n");
#ifdef AMD64_VM_NATIVE_TEST
    amd64_console_puts("Mach task VM: address-space switch PASS (Linux model, not CR3)\r\n");
#else
    amd64_console_puts("Mach task VM: hardware CR3 switch PASS (CPL0)\r\n");
#endif
}
