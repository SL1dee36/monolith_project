#include "kernel/sync.h"

void spinlock_initialize(spinlock_t *lock) {
    lock->lock_state = 0;
}

void spinlock_acquire(spinlock_t *lock) {
    while (__atomic_test_and_set(&lock->lock_state, __ATOMIC_ACQUIRE)) {
        /* Инструкция pause оптимизирует конвейер процессора в спин-цикле */
        __asm__ volatile ("pause");
    }
}

bool spinlock_try_acquire(spinlock_t *lock) {
    return !__atomic_test_and_set(&lock->lock_state, __ATOMIC_ACQUIRE);
}

void spinlock_release(spinlock_t *lock) {
    __atomic_clear(&lock->lock_state, __ATOMIC_RELEASE);
}
