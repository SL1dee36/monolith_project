/**
 * @file idt.h (mock для host-тестов)
 * @brief Заглушка (mock) интерфейса IDT и управления флагом прерываний для тестов на хосте.
 *
 * @details
 * Зачем нужен этот файл:
 *   Повторяет типы и объявления из `include/idt/idt.h` (с `extern "C"` для C++ тестов),
 *   но заменяет `static inline` функции с привилегированными инструкциями (`sti`, `cli`,
 *   `pushfq`) на обычные функции `interrupts_enable()`, `interrupts_disable()` и
 *   `interrupts_are_enabled()`. В пользовательском пространстве (Ring 3) при запуске
 *   юнит-тестов выполнение `cli`/`sti` запрещено процессором и вызывает сбой, поэтому
 *   тесты подменяют эти функции собственными счётчиками/флагами.
 *
 * Словарь терминов для разработчика:
 *   - **Привилегированные инструкции (`cli`, `sti`)**: инструкции CPU, доступные только в
 *     Ring 0 (ядро); в обычных программах (Ring 3) они вызывают `#GP` (General Protection Fault).
 *   - **Mock / Host-тесты**: см. пояснение в `tests/mocks/include/arch/io.h`.
 */

#ifndef MONOLITH_IDT_IDT_H
#define MONOLITH_IDT_IDT_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#define IDT_ENTRIES 256

#define IDT_GATE_INTERRUPT 0x8E
#define IDT_GATE_TRAP 0x8F
#define IDT_GATE_USER 0xEE

typedef struct {
    uint16_t isr_low;
    uint16_t kernel_cs;
    uint8_t ist;
    uint8_t type_attributes;
    uint16_t isr_mid;
    uint32_t isr_high;
    uint32_t reserved;
} __attribute__((packed)) idt_entry_t;

typedef struct {
    uint16_t limit;
    uint64_t base;
} __attribute__((packed)) idtr_t;

typedef struct {
    uint64_t rax;
    uint64_t rbx;
    uint64_t rcx;
    uint64_t rdx;
    uint64_t rsi;
    uint64_t rdi;
    uint64_t rbp;
    uint64_t r8;
    uint64_t r9;
    uint64_t r10;
    uint64_t r11;
    uint64_t r12;
    uint64_t r13;
    uint64_t r14;
    uint64_t r15;

    uint64_t vector;
    uint64_t error_code;

    uint64_t rip;
    uint64_t cs;
    uint64_t rflags;
    uint64_t rsp;
    uint64_t ss;
} __attribute__((packed)) interrupt_frame_t;

typedef void (*isr_handler_t)(interrupt_frame_t *frame);

#ifdef __cplusplus
extern "C" {
#endif

void idt_init(void);
void idt_set_descriptor(uint8_t vector, void *isr, uint8_t flags);
void idt_set_descriptor_ist(uint8_t vector, void *isr, uint8_t flags, uint8_t ist);
void idt_register_handler(uint8_t vector, isr_handler_t handler);
void idt_load(const idtr_t *idtr);
void isr_handler(interrupt_frame_t *frame);
void kernel_panic(const char *message, const interrupt_frame_t *frame) __attribute__((noreturn));
void serial_print(const char *str);

/* Подмена привилегированных инструкций для host-тестов. */
void interrupts_enable(void);
void interrupts_disable(void);
bool interrupts_are_enabled(void);

#ifdef __cplusplus
}
#endif

#endif /* MONOLITH_IDT_IDT_H */
