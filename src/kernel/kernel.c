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
#include "drivers/pit.h"
#include "lib/kprintf.h"
#include "mm/pmm.h"
#include "mm/vmm.h"
#include "mm/heap.h"
#include "kernel/sync.h"

void kmain(void);

static void kernel_test_timer_and_locks(void) {
    uint64_t start_ticks = timer_get_ticks();
    sleep_ms(50);
    uint64_t elapsed_ticks = timer_get_ticks() - start_ticks;
    kprintf("[TEST] Timer: sleep_ms(50) measured %u ms elapsed\n", elapsed_ticks);

    spinlock_t synchronization_lock = SPINLOCK_INITIALIZER;
    spinlock_acquire(&synchronization_lock);
    kprintf("[TEST] Spinlock: acquired successfully\n");
    spinlock_release(&synchronization_lock);
    kprintf("[TEST] Spinlock: released successfully\n");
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

    /* Таймер PIT 8254 (1000 Гц) */
    pit_initialize(PIT_TARGET_FREQUENCY_HZ);

    kernel_test_timer_and_locks();

    kprintf("[OK] Monolith Kernel: Step 4 initialized successfully\n");

    cpu_hang();
}
