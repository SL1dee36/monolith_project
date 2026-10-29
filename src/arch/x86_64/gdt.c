#include "arch/x86_64/gdt.h"
#include "arch/x86_64/tss.h"
#include "lib/kprintf.h"
#include "lib/string.h"

static gdt_entry_t global_gdt_table[GDT_TOTAL_ENTRIES] __attribute__((aligned(16)));
static gdtr_t gdtr_register;

static void gdt_set_standard_descriptor(size_t entry_index, uint16_t access_and_flags) {
    uint8_t access_byte = (uint8_t)(access_and_flags & 0xFF);
    uint8_t flags = (uint8_t)((access_and_flags >> 8) & 0xFF);

    global_gdt_table[entry_index].segment_limit_low = 0x0000;
    global_gdt_table[entry_index].base_address_low = 0x0000;
    global_gdt_table[entry_index].base_address_middle = 0x00;
    global_gdt_table[entry_index].access_byte = access_byte;
    global_gdt_table[entry_index].limit_and_flags = flags;
    global_gdt_table[entry_index].base_address_high = 0x00;
}

static void gdt_set_tss_descriptor(size_t entry_index, const task_state_segment_t *tss) {
    uint64_t tss_base = (uint64_t)tss;
    uint32_t tss_limit = (uint32_t)(sizeof(task_state_segment_t) - 1);
    gdt_tss_entry_t *tss_entry = (gdt_tss_entry_t *)&global_gdt_table[entry_index];

    tss_entry->segment_limit_low = (uint16_t)(tss_limit & 0xFFFF);
    tss_entry->base_address_low = (uint16_t)(tss_base & 0xFFFF);
    tss_entry->base_address_middle = (uint8_t)((tss_base >> 16) & 0xFF);
    tss_entry->access_byte = 0x89; /* Present, 64-bit Available TSS */
    tss_entry->limit_and_flags = (uint8_t)((tss_limit >> 16) & 0x0F);
    tss_entry->base_address_high = (uint8_t)((tss_base >> 24) & 0xFF);
    tss_entry->base_address_upper = (uint32_t)((tss_base >> 32) & 0xFFFFFFFF);
    tss_entry->reserved = 0;
}

void gdt_initialize(void) {
    tss_initialize();
    memset(global_gdt_table, 0, sizeof(global_gdt_table));

    /* Kernel Code: Access 0x9A, Long Mode Flag 0x20 */
    gdt_set_standard_descriptor(1, 0x209A);
    /* Kernel Data: Access 0x92, Flags 0x00 */
    gdt_set_standard_descriptor(2, 0x0092);
    /* User Data: Access 0xF2, Flags 0x00 */
    gdt_set_standard_descriptor(3, 0x00F2);
    /* User Code: Access 0xFA, Long Mode Flag 0x20 */
    gdt_set_standard_descriptor(4, 0x20FA);

    gdt_set_tss_descriptor(5, tss_get_structure());

    gdtr_register.limit = (uint16_t)(sizeof(global_gdt_table) - 1);
    gdtr_register.base = (uint64_t)&global_gdt_table[0];

    gdt_load_table(&gdtr_register);
    gdt_flush_segments(GDT_KERNEL_DATA_SELECTOR);
    gdt_load_task_register(GDT_TSS_SELECTOR);

    kprintf("[OK] GDT & TSS: initialized with emergency IST stacks\n");
}
