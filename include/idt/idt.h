/**
 * @file idt.h
 * @brief Интерфейс таблицы дескрипторов прерываний (IDT), кадра прерывания и паники ядра.
 *
 * @details
 * Зачем нужен этот файл:
 *   Прерывания и исключения — главный механизм реакции процессора на внешние события
 *   (нажатие клавиши, тик таймера) и ошибки выполнения кода (деление на ноль `#DE`,
 *   обращение к неразмеченной памяти `#PF`, невалидная инструкция `#UD`). Без настроенной
 *   **IDT** (Interrupt Descriptor Table) любое исключение или прерывание немедленно приведёт
 *   к **Triple Fault** и мгновенной перезагрузке компьютера.
 *
 * Как это работает:
 *   - В архитектуре x86-64 существует 256 векторов прерываний (`IDT_ENTRIES = 256`):
 *     - `0..31` — аппаратные исключения процессора (Exceptions);
 *     - `32..255` — внешние аппаратные прерывания (IRQ от PIC/APIC) и программные прерывания.
 *   - Каждая запись `idt_entry_t` (16 байт в 64-битном режиме) хранит 64-битный адрес
 *     обработчика (**ISR**), разбитый на три части (`isr_low`, `isr_mid`, `isr_high`),
 *     селектор кода ядра (`kernel_cs = 0x08`), индекс стека `ist` и флаги типа шлюза:
 *     - `IDT_GATE_INTERRUPT (0x8E)` — шлюз прерывания (CPU автоматически сбрасывает флаг `IF`,
 *       запрещая вложенные аппаратные прерывания на время входа);
 *     - `IDT_GATE_TRAP (0x8F)` — шлюз ловушки (флаг `IF` не сбрасывается);
 *     - `IDT_GATE_USER (0xEE)` — шлюз, который разрешено вызывать из пользовательского режима (Ring 3).
 *   - Структура `interrupt_frame_t` описывает точный порядок регистров на стеке в момент
 *     входа в C-обработчик `isr_handler`: сначала сохранённые в `idt.S` регистры общего
 *     назначения (`rax..r15`), затем номер вектора и код ошибки, затем сохранённые самим
 *     процессором `rip`, `cs`, `rflags`, `rsp`, `ss`.
 *
 * Словарь терминов для разработчика:
 *   - **IDT (Interrupt Descriptor Table)**: таблица из 256 записей, связывающая номер
 *     прерывания (вектор) с адресом функции-обработчика.
 *   - **ISR (Interrupt Service Routine)**: функция-обработчик прерывания или исключения.
 *   - **Вектор прерывания**: число от `0` до `255`, идентифицирующее источник события.
 *   - **Triple Fault**: тройная ошибка — ситуация, когда CPU не смог вызвать обработчик
 *     исключения, затем не смог вызвать обработчик Double Fault (`#DF`), после чего
 *     аппаратно сбрасывает систему.
 *   - **`RFLAGS` и бит `IF` (бит 9)**: регистр флагов процессора; бит `IF` (Interrupt Flag)
 *     определяет, разрешены ли сейчас маскируемые аппаратные прерывания (`sti`/`cli`).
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

void idt_init(void);
void idt_set_descriptor(uint8_t vector, void *isr, uint8_t flags);
void idt_set_descriptor_ist(uint8_t vector, void *isr, uint8_t flags, uint8_t ist);
void idt_register_handler(uint8_t vector, isr_handler_t handler);
void idt_load(const idtr_t *idtr);
void isr_handler(interrupt_frame_t *frame);
void kernel_panic(const char *message, const interrupt_frame_t *frame) __attribute__((noreturn));
void serial_print(const char *str);

static inline void interrupts_enable(void) {
    __asm__ volatile("sti" ::: "memory");
}

static inline void interrupts_disable(void) {
    __asm__ volatile("cli" ::: "memory");
}

static inline bool interrupts_are_enabled(void) {
    uint64_t rflags;
    __asm__ volatile("pushfq; pop %0" : "=r"(rflags));
    return (rflags & (1ULL << 9)) != 0;
}

#endif /* MONOLITH_IDT_IDT_H */
