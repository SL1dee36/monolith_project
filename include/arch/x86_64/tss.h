#ifndef MONOLITH_ARCH_X86_64_TSS_H
#define MONOLITH_ARCH_X86_64_TSS_H

#include <stdint.h>
#include <stddef.h>

#define TSS_EMERGENCY_STACK_SIZE 4096

typedef struct {
    uint32_t reserved_0;
    uint64_t ring0_stack_pointer;
    uint64_t ring1_stack_pointer;
    uint64_t ring2_stack_pointer;
    uint64_t reserved_1;
    uint64_t interrupt_stack_table_1;
    uint64_t interrupt_stack_table_2;
    uint64_t interrupt_stack_table_3;
    uint64_t interrupt_stack_table_4;
    uint64_t interrupt_stack_table_5;
    uint64_t interrupt_stack_table_6;
    uint64_t interrupt_stack_table_7;
    uint64_t reserved_2;
    uint16_t reserved_3;
    uint16_t io_map_base_address;
} __attribute__((packed)) task_state_segment_t;

void tss_initialize(void);
const task_state_segment_t *tss_get_structure(void);
void tss_set_kernel_stack(uint64_t stack_address);

#endif /* MONOLITH_ARCH_X86_64_TSS_H */
