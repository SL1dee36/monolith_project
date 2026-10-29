#ifndef MONOLITH_KERNEL_THREAD_H
#define MONOLITH_KERNEL_THREAD_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#define THREAD_STACK_CAPACITY 8192

typedef enum {
    THREAD_STATE_READY,
    THREAD_STATE_RUNNING,
    THREAD_STATE_SLEEPING,
    THREAD_STATE_TERMINATED
} thread_state_t;

typedef void (*thread_entry_point_t)(void *argument);

typedef struct thread {
    uint64_t thread_id;
    thread_state_t state;
    uint64_t saved_stack_pointer;
    void *allocated_stack_base;
    const char *name;
    struct thread *next_thread;
} thread_t;

typedef struct {
    const char *name;
    thread_entry_point_t entry_point;
    void *argument;
} thread_creation_parameters_t;

#endif /* MONOLITH_KERNEL_THREAD_H */
