#ifndef MONOLITH_KERNEL_SHELL_H
#define MONOLITH_KERNEL_SHELL_H

#include <stdint.h>
#include <stddef.h>

void shell_initialize(void);
void shell_thread_entry(void *thread_argument);

#endif /* MONOLITH_KERNEL_SHELL_H */
