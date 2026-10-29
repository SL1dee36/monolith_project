#include "kernel/sched.h"
#include "kernel/sync.h"
#include "kernel/panic.h"
#include "arch/x86_64/cpu.h"
#include "mm/heap.h"
#include "lib/kprintf.h"

extern void context_switch(uint64_t *previous_stack, uint64_t next_stack);
extern void thread_trampoline_stub(void);

static thread_t *current_thread = NULL;
static thread_t *thread_queue_head = NULL;
static uint64_t next_thread_id = 1;
static thread_t bootstrap_thread;

static uint64_t sched_setup_stack(void *stack_base, const thread_creation_parameters_t *params) {
    uint64_t *stack_top = (uint64_t *)((uintptr_t)stack_base + THREAD_STACK_CAPACITY);
    stack_top = (uint64_t *)((uintptr_t)stack_top & ~0xFULL);

    /* Раскладка стека в порядке выталкивания pop: rbp, rbx, r12, r13, r14, r15, ret */
    *(--stack_top) = (uint64_t)thread_trampoline_stub;
    *(--stack_top) = 0;                                 /* r15 */
    *(--stack_top) = 0;                                 /* r14 */
    *(--stack_top) = (uint64_t)params->argument;       /* r13: аргумент функции */
    *(--stack_top) = (uint64_t)params->entry_point;    /* r12: адрес функции */
    *(--stack_top) = 0;                                 /* rbx */
    *(--stack_top) = 0;                                 /* rbp (снимается первым) */

    return (uint64_t)stack_top;
}

static void sched_append_thread(thread_t *thread) {
    if (thread_queue_head == NULL) {
        thread_queue_head = thread;
        thread->next_thread = thread;
        return;
    }
    thread_t *tail = thread_queue_head;
    while (tail->next_thread != thread_queue_head) {
        tail = tail->next_thread;
    }
    tail->next_thread = thread;
    thread->next_thread = thread_queue_head;
}

thread_t *sched_create_thread(const thread_creation_parameters_t *params) {
    thread_t *thread = (thread_t *)kmalloc(sizeof(thread_t));
    void *stack = kmalloc(THREAD_STACK_CAPACITY);
    if (thread == NULL || stack == NULL) {
        panic("Scheduler: Out of memory for thread creation");
    }

    thread->thread_id = next_thread_id++;
    thread->state = THREAD_STATE_READY;
    thread->allocated_stack_base = stack;
    thread->name = params->name;
    thread->saved_stack_pointer = sched_setup_stack(stack, params);

    sched_append_thread(thread);
    kprintf("[SCHED] Created thread %u: '%s'\n", (uint32_t)thread->thread_id, thread->name);
    return thread;
}

void sched_initialize(void) {
    bootstrap_thread.thread_id = 0;
    bootstrap_thread.state = THREAD_STATE_RUNNING;
    bootstrap_thread.name = "bootstrap_kmain";
    bootstrap_thread.allocated_stack_base = NULL;
    bootstrap_thread.saved_stack_pointer = 0;

    current_thread = &bootstrap_thread;
    sched_append_thread(&bootstrap_thread);

    kprintf("[OK] Scheduler: Preemptive Round-Robin initialized\n");
}

static thread_t *sched_find_next_ready(thread_t *origin) {
    thread_t *candidate = origin->next_thread;
    while (candidate->state != THREAD_STATE_READY && candidate->state != THREAD_STATE_RUNNING) {
        candidate = candidate->next_thread;
        if (candidate == origin) {
            return NULL;
        }
    }
    return candidate;
}

void sched_yield(void) {
    bool interrupts_enabled = cpu_are_interrupts_enabled();
    cpu_disable_interrupts();

    if (current_thread == NULL || thread_queue_head == NULL) {
        if (interrupts_enabled) cpu_enable_interrupts();
        return;
    }

    thread_t *prev = current_thread;
    thread_t *next = sched_find_next_ready(prev);

    if (next == NULL || next == prev) {
        if (interrupts_enabled) cpu_enable_interrupts();
        return;
    }

    if (prev->state == THREAD_STATE_RUNNING) {
        prev->state = THREAD_STATE_READY;
    }
    next->state = THREAD_STATE_RUNNING;
    current_thread = next;

    context_switch(&prev->saved_stack_pointer, next->saved_stack_pointer);

    if (interrupts_enabled) {
        cpu_enable_interrupts();
    }
}

void sched_timer_tick(void) {
    static uint32_t tick_counter = 0;
    /* Квант времени планировщика: вытеснение каждые 10 миллисекунд */
    if (++tick_counter % 10 == 0) {
        sched_yield();
    }
}

void sched_thread_exit(void) {
    cpu_disable_interrupts();
    if (current_thread != NULL) {
        current_thread->state = THREAD_STATE_TERMINATED;
        kprintf("[SCHED] Thread %u: '%s' exited\n", (uint32_t)current_thread->thread_id, current_thread->name);
    }
    sched_yield();
    for (;;) {
        __asm__ volatile ("hlt");
    }
}

thread_t *sched_get_current_thread(void) {
    return current_thread;
}

static void print_thread_entry(const thread_t *thread) {
    const char *state_name = "READY";
    if (thread->state == THREAD_STATE_RUNNING) state_name = "RUNNING";
    else if (thread->state == THREAD_STATE_SLEEPING) state_name = "SLEEP";
    else if (thread->state == THREAD_STATE_TERMINATED) state_name = "DEAD";

    kprintf(" TID: %u | Status: %s | Name: '%s'\n",
            (uint32_t)thread->thread_id, state_name, thread->name);
}

void sched_print_threads(void) {
    if (thread_queue_head == NULL) {
        kprintf("No active threads in system\n");
        return;
    }
    kprintf("=== Active Kernel Threads ===\n");
    thread_t *iterator = thread_queue_head;
    do {
        print_thread_entry(iterator);
        iterator = iterator->next_thread;
    } while (iterator != thread_queue_head);
}
