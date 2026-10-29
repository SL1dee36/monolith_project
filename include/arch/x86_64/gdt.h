#ifndef MONOLITH_ARCH_X86_64_GDT_H
#define MONOLITH_ARCH_X86_64_GDT_H

#include <stdint.h>
#include <stddef.h>

#define GDT_KERNEL_CODE_SELECTOR 0x08
#define GDT_KERNEL_DATA_SELECTOR 0x10
#define GDT_USER_DATA_SELECTOR   0x18
#define GDT_USER_CODE_SELECTOR   0x20
#define GDT_TSS_SELECTOR         0x28

#define GDT_TOTAL_ENTRIES 7

typedef struct {
    uint16_t segment_limit_low;
    uint16_t base_address_low;
    uint8_t  base_address_middle;
    uint8_t  access_byte;
    uint8_t  limit_and_flags;
    uint8_t  base_address_high;
} __attribute__((packed)) gdt_entry_t;

typedef struct {
    uint16_t segment_limit_low;
    uint16_t base_address_low;
    uint8_t  base_address_middle;
    uint8_t  access_byte;
    uint8_t  limit_and_flags;
    uint8_t  base_address_high;
    uint32_t base_address_upper;
    uint32_t reserved;
} __attribute__((packed)) gdt_tss_entry_t;

typedef struct {
    uint16_t limit;
    uint64_t base;
} __attribute__((packed)) gdtr_t;

void gdt_initialize(void);
void gdt_load_table(const gdtr_t *gdtr);
void gdt_flush_segments(uint16_t data_selector);
void gdt_load_task_register(uint16_t tss_selector);

#endif /* MONOLITH_ARCH_X86_64_GDT_H */
