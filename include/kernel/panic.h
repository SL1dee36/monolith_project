#ifndef MONOLITH_KERNEL_PANIC_H
#define MONOLITH_KERNEL_PANIC_H

#include <stdint.h>
#include <stddef.h>

struct interrupt_frame;

void kernel_panic(const char *panic_message, const struct interrupt_frame *frame) __attribute__((noreturn));
void panic(const char *panic_message) __attribute__((noreturn));

#endif /* MONOLITH_KERNEL_PANIC_H */
