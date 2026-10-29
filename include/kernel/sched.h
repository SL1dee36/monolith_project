#ifndef MONOLITH_KERNEL_SCHED_H
#define MONOLITH_KERNEL_SCHED_H

#include "kernel/thread.h"

void sched_initialize(void);
thread_t *sched_create_thread(const thread_creation_parameters_t *parameters);
void sched_yield(void);
void sched_timer_tick(void);
void sched_thread_exit(void) __attribute__((noreturn));
thread_t *sched_get_current_thread(void);
void sched_print_threads(void);

#endif /* MONOLITH_KERNEL_SCHED_H */
