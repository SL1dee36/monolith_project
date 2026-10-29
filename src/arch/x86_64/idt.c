#include "arch/x86_64/idt.h"
#include "kernel/panic.h"
#include "lib/kprintf.h"

static idt_entry_t idt_table[IDT_MAX_DESCRIPTORS] __attribute__((aligned(0x10)));
static idtr_t idtr_register;
static interrupt_handler_t isr_handlers_table[IDT_MAX_DESCRIPTORS];

extern void *isr_stub_table[IDT_MAX_DESCRIPTORS];

static const char *const exception_names[32] = {
    [0]  = "Divide-by-zero Error (#DE)",
    [1]  = "Debug Exception (#DB)",
    [2]  = "Non-maskable Interrupt (NMI)",
    [3]  = "Breakpoint (#BP)",
    [4]  = "Overflow (#OF)",
    [5]  = "Bound Range Exceeded (#BR)",
    [6]  = "Invalid Opcode (#UD)",
    [7]  = "Device Not Available (#NM)",
    [8]  = "Double Fault (#DF)",
    [9]  = "Coprocessor Segment Overrun",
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
    [31] = "Reserved"
};

static inline uint16_t get_kernel_code_selector(void) {
    uint16_t code_segment;
    __asm__ volatile ("mov %%cs, %0" : "=r"(code_segment));
    return code_segment;
}

void idt_set_gate(const idt_gate_config_t *configuration) {
    uint64_t handler_address = (uint64_t)configuration->handler_address;
    uint8_t vector = configuration->vector_number;

    idt_table[vector].isr_low = (uint16_t)(handler_address & 0xFFFF);
    idt_table[vector].kernel_cs = get_kernel_code_selector();
    idt_table[vector].ist = (uint8_t)(configuration->ist_index & 0x07);
    idt_table[vector].type_attributes = configuration->type_attributes;
    idt_table[vector].isr_mid = (uint16_t)((handler_address >> 16) & 0xFFFF);
    idt_table[vector].isr_high = (uint32_t)((handler_address >> 32) & 0xFFFFFFFF);
    idt_table[vector].reserved = 0;
}

void idt_set_default_gate(uint8_t vector_number, void *handler_address) {
    idt_gate_config_t configuration = {
        .vector_number = vector_number,
        .type_attributes = IDT_GATE_INTERRUPT,
        .ist_index = 0,
        .handler_address = handler_address
    };
    idt_set_gate(&configuration);
}

void idt_register_handler(uint8_t vector_number, interrupt_handler_t handler) {
    isr_handlers_table[vector_number] = handler;
}

void isr_handler(interrupt_frame_t *frame) {
    if (frame == NULL) {
        return;
    }
    if (isr_handlers_table[frame->vector_number] != NULL) {
        isr_handlers_table[frame->vector_number](frame);
        return;
    }
    if (frame->vector_number < 32) {
        const char *name = exception_names[frame->vector_number];
        kernel_panic(name != NULL ? name : "Unhandled CPU Exception", frame);
    }
}

void idt_initialize(void) {
    for (size_t index = 0; index < IDT_MAX_DESCRIPTORS; index++) {
        isr_handlers_table[index] = NULL;
        idt_set_default_gate((uint8_t)index, isr_stub_table[index]);
    }

    /* Double Fault (#DF, Vector 8) переключается на аварийный стек IST1 */
    idt_gate_config_t double_fault_gate = {
        .vector_number = 8,
        .type_attributes = IDT_GATE_INTERRUPT,
        .ist_index = 1,
        .handler_address = isr_stub_table[8]
    };
    idt_set_gate(&double_fault_gate);

    /* Page Fault (#PF, Vector 14) переключается на аварийный стек IST2 */
    idt_gate_config_t page_fault_gate = {
        .vector_number = 14,
        .type_attributes = IDT_GATE_INTERRUPT,
        .ist_index = 2,
        .handler_address = isr_stub_table[14]
    };
    idt_set_gate(&page_fault_gate);

    idtr_register.limit = (uint16_t)(sizeof(idt_table) - 1);
    idtr_register.base = (uint64_t)&idt_table[0];
    idt_load(&idtr_register);
    kprintf("[OK] IDT: 256 descriptors initialized (IST1 for #DF, IST2 for #PF)\n");
}
