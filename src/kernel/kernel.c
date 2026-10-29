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

void kmain(void);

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

    /* Безопасное включение прерываний CPU: благодаря маскированию PIC ложных сбоев нет */
    cpu_enable_interrupts();
    kprintf("[OK] CPU Interrupts: enabled (IF=1)\n");

    kprintf("[OK] Monolith Kernel: Step 2 initialized successfully\n");

    cpu_hang();
}
