#include "arch/x86_64/tss.h"
#include "lib/string.h"

static uint8_t double_fault_emergency_stack[TSS_EMERGENCY_STACK_SIZE] __attribute__((aligned(16)));
static uint8_t page_fault_emergency_stack[TSS_EMERGENCY_STACK_SIZE] __attribute__((aligned(16)));

static task_state_segment_t global_task_state_segment __attribute__((aligned(16)));

void tss_initialize(void) {
    memset(&global_task_state_segment, 0, sizeof(task_state_segment_t));

    /* Стек растет вниз, поэтому указатель IST устанавливается на верхнюю границу буфера */
    uint64_t double_fault_top = (uint64_t)double_fault_emergency_stack + TSS_EMERGENCY_STACK_SIZE;
    uint64_t page_fault_top = (uint64_t)page_fault_emergency_stack + TSS_EMERGENCY_STACK_SIZE;

    global_task_state_segment.interrupt_stack_table_1 = double_fault_top;
    global_task_state_segment.interrupt_stack_table_2 = page_fault_top;
    global_task_state_segment.io_map_base_address = (uint16_t)sizeof(task_state_segment_t);
}

const task_state_segment_t *tss_get_structure(void) {
    return &global_task_state_segment;
}

void tss_set_kernel_stack(uint64_t stack_address) {
    global_task_state_segment.ring0_stack_pointer = stack_address;
}
