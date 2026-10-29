#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <limine.h>

#include "limine_reqs.h"
#include "arch/x86_64/cpu.h"
#include "arch/x86_64/gdt.h"
#include "arch/x86_64/pic.h"
#include "arch/x86_64/idt.h"
#include "drivers/serial.h"
#include "lib/kprintf.h"
#include "mm/pmm.h"
#include "mm/vmm.h"
#include "mm/heap.h"

void kmain(void);

static void kernel_test_memory_subsystem(void) {
    void *small_chunk = kmalloc(64);
    void *large_chunk = kmalloc(8192);

    kprintf("[TEST] Heap: Allocated 64B at %p, 8KB at %p\n", small_chunk, large_chunk);

    kfree(small_chunk);
    kfree(large_chunk);

    kprintf("[TEST] Heap: Freed allocations successfully\n");
}

void kmain(void) {
    if (LIMINE_BASE_REVISION_SUPPORTED == false) {
        cpu_hang();
    }

    serial_port_initialize(SERIAL_COM1_BASE_PORT);
    kprintf("\n[INIT] Monolith Kernel early boot\n");

    /* Инициализация собственной GDT, TSS и аварийных стеков IST */
    gdt_initialize();

    /* Ремаппинг PIC 8259 во избежание коллизий с исключениями CPU */
    pic_remap_and_mask(PIC_REMAP_OFFSET_MASTER, PIC_REMAP_OFFSET_SLAVE);

    /* Инициализация таблицы прерываний IDT */
    idt_initialize();

    /* Безопасное включение прерываний CPU */
    cpu_enable_interrupts();
    kprintf("[OK] CPU Interrupts: enabled (IF=1)\n");

    /* Подсистема памяти: PMM -> VMM -> SLAB Heap */
    pmm_initialize();
    vmm_initialize();
    heap_initialize();

    kernel_test_memory_subsystem();

    kprintf("[OK] Monolith Kernel: Step 3 initialized successfully\n");

    cpu_hang();
}
