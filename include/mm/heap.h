#ifndef HEAP_H
#define HEAP_H

#include <stddef.h>

/* Должен быть вызван до первого kmalloc. */
void heap_init(void);

/* Выделяет блок памяти размером size байт. NULL, если не вышло. */
void *kmalloc(size_t size);

/* Освобождает ранее выделенный блок. */
void kfree(void *ptr);

#endif /* HEAP_H */