/**
 * @file idt.c
 * @brief Инициализация IDT, диспетчеризация исключений/прерываний и обработчик `kernel_panic`.
 *
 * @details
 * Зачем нужен этот файл:
 *   Заполняет таблицу дескрипторов прерываний (IDT) адресами 256 ассемблерных заглушек
 *   (`isr_stub_table`), загружает её в процессор (`idt_load`), маршрутизирует пришедшие
 *   прерывания к зарегистрированным C-обработчикам (`isr_handlers`), а при необработанном
 *   исключении процессора (например, Page Fault `#PF` или General Protection Fault `#GP`)
 *   печатает подробный дамп регистров в последовательный порт `COM1` и останавливает систему
 *   через `kernel_panic()`.
 *
 * Как это работает:
 *   1. `idt_init()` прописывает все 256 векторов в массив `idt[]` (выровненный на 16 байт)
 *      с селектором кода ядра `GDT_KERNEL_CODE` и загружает регистр `IDTR`.
 *   2. Когда происходит прерывание, процессор вызывает `isr_stub_N` из `idt.S`, который
 *      сохраняет регистры и передаёт указатель на `interrupt_frame_t` в `isr_handler()`.
 *   3. `isr_handler()` проверяет, зарегистрирован ли пользовательский/драйверный обработчик
 *      в массиве `isr_handlers[vector]`:
 *      - если да — вызывает его;
 *      - если нет и вектор `< 32` (аппаратное исключение CPU) — вызывает `kernel_panic()`,
 *        выводя имя исключения, код ошибки, `RIP`, `RSP`, `CR2` (адрес ошибки страницы) и `CR3`.
 *   4. Вывод в `COM1` внутри `idt.c` реализован автономно через прямые `inb`/`outb` (без
 *      зависимости от сложных подсистем), чтобы паника сработала даже при повреждении ядра.
 *
 * Словарь терминов для разработчика:
 *   - **IDTR**: регистр процессора (аналог GDTR), хранящий размер и базовый адрес IDT.
 *   - **Исключения CPU (векторы 0..31)**: синхронные ошибки выполнения инструкций (`#DE` —
 *     деление на ноль, `#UD` — неверная инструкция, `#DF` — двойная ошибка, `#GP` —
 *     нарушение защиты, `#PF` — ошибка страницы памяти).
 *   - **Регистр `CR2`**: управляющий регистр x86-64, в который CPU автоматически записывает
 *     виртуальный адрес, вызвавший ошибку страницы (`#PF`).
 *   - **Регистр `CR3`**: управляющий регистр, хранящий физический адрес корневой таблицы
 *     страниц (`PML4`) текущего адресного пространства.
 */

#include "idt/idt.h"
#include "idt/irq.h"
#include "gdt/gdt.h"

static idt_entry_t idt[IDT_ENTRIES] __attribute__((aligned(0x10)));
static idtr_t idtr;
static isr_handler_t isr_handlers[IDT_ENTRIES];

extern void *isr_stub_table[IDT_ENTRIES];

static const char *const exception_names[32] = {[0] = "Divide-by-zero Error (#DE)",
                                                [1] = "Debug Exception (#DB)",
                                                [2] = "Non-maskable Interrupt (NMI)",
                                                [3] = "Breakpoint (#BP)",
                                                [4] = "Overflow (#OF)",
                                                [5] = "Bound Range Exceeded (#BR)",
                                                [6] = "Invalid Opcode (#UD)",
                                                [7] = "Device Not Available (#NM)",
                                                [8] = "Double Fault (#DF)",
                                                [9] = "Coprocessor Segment Overrun",
                                                [10] = "Invalid TSS (#TS)",
                                                [11] = "Segment Not Present (#NP)",
                                                [12] = "Stack-Segment Fault (#SS)",
                                                [13] = "General Protection Fault (#GP)",
                                                [14] = "Page Fault (#PF)",
                                                [15] = "Reserved",
                                                [16] = "x87 Floating-Point Exception (#MF)",
                                                [17] = "Alignment Check (#AC)",
                                                [18] = "Machine Check (#MC)",
                                                [19] = "SIMD Floating-Point Exception (#XM)",
                                                [20] = "Virtualization Exception (#VE)",
                                                [21] = "Control Protection Exception (#CP)",
                                                [22] = "Reserved",
                                                [23] = "Reserved",
                                                [24] = "Reserved",
                                                [25] = "Reserved",
                                                [26] = "Reserved",
                                                [27] = "Reserved",
                                                [28] = "Reserved",
                                                [29] = "VMM Communication Exception (#VC)",
                                                [30] = "Security Exception (#SX)",
                                                [31] = "Reserved"};

static inline uint64_t read_cr2(void) {
    uint64_t cr2_val;
    __asm__ volatile("mov %%cr2, %0" : "=r"(cr2_val));
    return cr2_val;
}

static inline uint64_t read_cr3(void) {
    uint64_t cr3_val;
    __asm__ volatile("mov %%cr3, %0" : "=r"(cr3_val));
    return cr3_val;
}

static inline void outb(uint16_t port, uint8_t val) {
    __asm__ volatile("outb %0, %1" : : "a"(val), "Nd"(port));
}

static inline uint8_t inb(uint16_t port) {
    uint8_t ret;
    __asm__ volatile("inb %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}

static void serial_putc(char c) {
    while ((inb(0x3F8 + 5) & 0x20) == 0) {
    }
    if (c == '\n') {
        outb(0x3F8, (uint8_t)'\r');
    }
    outb(0x3F8, (uint8_t)c);
}

static void serial_puts(const char *s) {
    if (s == NULL) {
        return;
    }
    while (*s != '\0') {
        serial_putc(*s);
        s++;
    }
}

static void serial_puthex(uint64_t val) {
    static const char digits[] = "0123456789ABCDEF";
    serial_puts("0x");
    for (int i = 60; i >= 0; i -= 4) {
        serial_putc(digits[(val >> i) & 0x0F]);
    }
}

static void serial_putdec(uint64_t val) {
    if (val == 0) {
        serial_putc('0');
        return;
    }
    char buf[21];
    int len = 0;
    while (val > 0) {
        buf[len++] = (char)('0' + (val % 10));
        val /= 10;
    }
    for (int i = len - 1; i >= 0; i--) {
        serial_putc(buf[i]);
    }
}

static void panic_print_vector(const interrupt_frame_t *frame) {
    serial_puts("Vector:  ");
    serial_putdec(frame->vector);
    if (frame->vector < 32 && exception_names[frame->vector] != NULL) {
        serial_puts(" (");
        serial_puts(exception_names[frame->vector]);
        serial_puts(")");
    }
    serial_puts("\n");
}

static void panic_print_cpu_state(const interrupt_frame_t *frame) {
    serial_puts("Error:   ");
    serial_puthex(frame->error_code);
    serial_puts("\n");

    if (frame->vector == 14) {
        serial_puts("CR2:     ");
        serial_puthex(read_cr2());
        serial_puts("\n");
    }
    serial_puts("CR3:     ");
    serial_puthex(read_cr3());
    serial_puts("\n\n");

    serial_puts("RIP: ");
    serial_puthex(frame->rip);
    serial_puts("   CS:     ");
    serial_puthex(frame->cs);
    serial_puts("\n");
    serial_puts("RSP: ");
    serial_puthex(frame->rsp);
    serial_puts("   SS:     ");
    serial_puthex(frame->ss);
    serial_puts("\n");
    serial_puts("RFLAGS: ");
    serial_puthex(frame->rflags);
    serial_puts("\n\n");
}

static void panic_print_gprs(const interrupt_frame_t *frame) {
    serial_puts("RAX: ");
    serial_puthex(frame->rax);
    serial_puts("   RBX: ");
    serial_puthex(frame->rbx);
    serial_puts("\n");
    serial_puts("RCX: ");
    serial_puthex(frame->rcx);
    serial_puts("   RDX: ");
    serial_puthex(frame->rdx);
    serial_puts("\n");
    serial_puts("RSI: ");
    serial_puthex(frame->rsi);
    serial_puts("   RDI: ");
    serial_puthex(frame->rdi);
    serial_puts("\n");
    serial_puts("RBP: ");
    serial_puthex(frame->rbp);
    serial_puts("   R8:  ");
    serial_puthex(frame->r8);
    serial_puts("\n");
    serial_puts("R9:  ");
    serial_puthex(frame->r9);
    serial_puts("   R10: ");
    serial_puthex(frame->r10);
    serial_puts("\n");
    serial_puts("R11: ");
    serial_puthex(frame->r11);
    serial_puts("   R12: ");
    serial_puthex(frame->r12);
    serial_puts("\n");
    serial_puts("R13: ");
    serial_puthex(frame->r13);
    serial_puts("   R14: ");
    serial_puthex(frame->r14);
    serial_puts("\n");
    serial_puts("R15: ");
    serial_puthex(frame->r15);
    serial_puts("\n");
}

void kernel_panic(const char *message, const interrupt_frame_t *frame) {
    interrupts_disable();

    serial_puts("\n======================= KERNEL PANIC =======================\n");
    if (message != NULL) {
        serial_puts("Message: ");
        serial_puts(message);
        serial_puts("\n");
    }

    if (frame != NULL) {
        panic_print_vector(frame);
        panic_print_cpu_state(frame);
        panic_print_gprs(frame);
    }

    serial_puts("System halted.\n");
    serial_puts("============================================================\n");

    for (;;) {
        __asm__ volatile("hlt");
    }
}

void idt_set_descriptor_ist(uint8_t vector, void *isr, uint8_t flags, uint8_t ist) {
    uint64_t isr_addr = (uint64_t)isr;

    idt[vector].isr_low = (uint16_t)(isr_addr & 0xFFFF);
    /* Селектор из нашей GDT, а не текущий CS: не зависим от порядка init. */
    idt[vector].kernel_cs = GDT_KERNEL_CODE;
    idt[vector].ist = (uint8_t)(ist & 0x07);
    idt[vector].type_attributes = flags;
    idt[vector].isr_mid = (uint16_t)((isr_addr >> 16) & 0xFFFF);
    idt[vector].isr_high = (uint32_t)((isr_addr >> 32) & 0xFFFFFFFF);
    idt[vector].reserved = 0;
}

void idt_set_descriptor(uint8_t vector, void *isr, uint8_t flags) {
    idt_set_descriptor_ist(vector, isr, flags, 0);
}

void idt_register_handler(uint8_t vector, isr_handler_t handler) {
    isr_handlers[vector] = handler;
}

void isr_handler(interrupt_frame_t *frame) {
    if (frame == NULL) {
        return;
    }

    if (isr_handlers[frame->vector] != NULL) {
        isr_handlers[frame->vector](frame);
        return;
    }

    if (frame->vector < 32) {
        const char *name = exception_names[frame->vector];
        kernel_panic(name != NULL ? name : "Unhandled CPU Exception", frame);
    }
}

void serial_print(const char *str) {
    serial_puts(str);
}

void idt_init(void) {

    for (size_t i = 0; i < IDT_ENTRIES; i++) {
        isr_handlers[i] = NULL;
    }

    for (size_t i = 0; i < IDT_ENTRIES; i++) {
        idt_set_descriptor((uint8_t)i, isr_stub_table[i], IDT_GATE_INTERRUPT);
    }

    idtr.limit = (uint16_t)(sizeof(idt) - 1);
    idtr.base = (uint64_t)&idt[0];

    idt_load(&idtr);

    irq_init();

    serial_puts("[OK] IDT: 256 descriptors initialized\n");
}
