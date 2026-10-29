#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <limine.h>

#include "limine_reqs.h"
#include "arch/x86_64/cpu.h"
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

    idt_initialize();
    kprintf("[OK] Monolith Kernel: Step 1 initialized successfully\n");

    cpu_hang();
}
