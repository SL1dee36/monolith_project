#ifndef MONOLITH_KERNEL_SYNC_H
#define MONOLITH_KERNEL_SYNC_H

#include <stdint.h>
#include <stdbool.h>

typedef struct {
    volatile uint32_t lock_state;
} spinlock_t;

#define SPINLOCK_INITIALIZER { .lock_state = 0 }

void spinlock_initialize(spinlock_t *lock);
void spinlock_acquire(spinlock_t *lock);
bool spinlock_try_acquire(spinlock_t *lock);
void spinlock_release(spinlock_t *lock);

#endif /* MONOLITH_KERNEL_SYNC_H */
