#ifndef MONOLITH_ARCH_X86_64_CPU_H
#define MONOLITH_ARCH_X86_64_CPU_H

#include <stdint.h>
#include <stdbool.h>

static inline void cpu_halt(void) {
    __asm__ volatile ("hlt");
}

static inline void cpu_enable_interrupts(void) {
    __asm__ volatile ("sti");
}

static inline void cpu_disable_interrupts(void) {
    __asm__ volatile ("cli");
}

static inline bool cpu_are_interrupts_enabled(void) {
    uint64_t processor_flags;
    __asm__ volatile ("pushfq; pop %0" : "=r"(processor_flags));
    /* Бит 9 во флагах RFLAGS отвечает за IF (Interrupt Enable Flag) */
    return (processor_flags & (1ULL << 9)) != 0;
}

static inline void cpu_hang(void) __attribute__((noreturn));
static inline void cpu_hang(void) {
    cpu_disable_interrupts();
    for (;;) {
        cpu_halt();
    }
}

static inline uint64_t cpu_read_cr0(void) {
    uint64_t register_cr0;
    __asm__ volatile ("mov %%cr0, %0" : "=r"(register_cr0));
    return register_cr0;
}

static inline void cpu_write_cr0(uint64_t register_cr0) {
    __asm__ volatile ("mov %0, %%cr0" : : "r"(register_cr0) : "memory");
}

static inline uint64_t cpu_read_cr2(void) {
    uint64_t register_cr2;
    __asm__ volatile ("mov %%cr2, %0" : "=r"(register_cr2));
    return register_cr2;
}

static inline uint64_t cpu_read_cr3(void) {
    uint64_t register_cr3;
    __asm__ volatile ("mov %%cr3, %0" : "=r"(register_cr3));
    return register_cr3;
}

static inline void cpu_write_cr3(uint64_t register_cr3) {
    __asm__ volatile ("mov %0, %%cr3" : : "r"(register_cr3) : "memory");
}

static inline uint64_t cpu_read_cr4(void) {
    uint64_t register_cr4;
    __asm__ volatile ("mov %%cr4, %0" : "=r"(register_cr4));
    return register_cr4;
}

static inline void cpu_write_cr4(uint64_t register_cr4) {
    __asm__ volatile ("mov %0, %%cr4" : : "r"(register_cr4) : "memory");
}

static inline uint64_t cpu_read_rflags(void) {
    uint64_t processor_flags;
    __asm__ volatile ("pushfq; pop %0" : "=r"(processor_flags));
    return processor_flags;
}

static inline void cpu_invalidate_page(uint64_t virtual_address) {
    __asm__ volatile ("invlpg (%0)" : : "r"(virtual_address) : "memory");
}

#endif /* MONOLITH_ARCH_X86_64_CPU_H */
