#ifndef MONOLITH_MM_HEAP_H
#define MONOLITH_MM_HEAP_H

#include <stdint.h>
#include <stddef.h>

void heap_initialize(void);

void *kmalloc(size_t byte_count);
void *kzalloc(size_t byte_count);
void kfree(void *memory_pointer);

#endif /* MONOLITH_MM_HEAP_H */
