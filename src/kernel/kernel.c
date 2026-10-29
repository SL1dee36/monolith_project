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
#include "drivers/framebuffer.h"
#include "drivers/console.h"
#include "drivers/keyboard.h"
#include "lib/kprintf.h"
#include "mm/pmm.h"
#include "mm/vmm.h"
#include "mm/heap.h"
#include "kernel/sync.h"
#include "kernel/sched.h"
#include "kernel/shell.h"

void kmain(void);

static void thread_alpha_worker(void *argument) {
    (void)argument;
    for (int step = 1; step <= 3; step++) {
        kprintf("[THREAD-ALPHA] Step %d/3 executing (tid=%u)\n",
                step, (uint32_t)sched_get_current_thread()->thread_id);
        sleep_ms(25);
    }
    kprintf("[THREAD-ALPHA] Execution finished\n");
}

static void thread_beta_worker(void *argument) {
    (void)argument;
    for (int step = 1; step <= 3; step++) {
        kprintf("[THREAD-BETA] Step %d/3 executing (tid=%u)\n",
                step, (uint32_t)sched_get_current_thread()->thread_id);
        sleep_ms(25);
    }
    kprintf("[THREAD-BETA] Execution finished\n");
}

static void video_subsystem_initialize(void) {
    if (framebuffer_initialize()) {
        console_initialize();
        struct screen_dimensions dimensions = framebuffer_get_dimensions();
        kprintf("[OK] Framebuffer: %ux%u Direct VRAM initialized\n",
                dimensions.width, dimensions.height);
        kprintf("[OK] Console: Monolith Dark theme activated\n");
    }
}

static void spawn_demo_threads(void) {
    thread_creation_parameters_t alpha_params = {
        .name = "worker_alpha",
        .entry_point = thread_alpha_worker,
        .argument = NULL
    };
    sched_create_thread(&alpha_params);

    thread_creation_parameters_t beta_params = {
        .name = "worker_beta",
        .entry_point = thread_beta_worker,
        .argument = NULL
    };
    sched_create_thread(&beta_params);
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

    /* Инициализация видеоподсистемы и экранной консоли */
    video_subsystem_initialize();

    /* Подсистема памяти: PMM -> VMM -> SLAB Heap */
    pmm_initialize();
    vmm_initialize();
    heap_initialize();

    /* Таймер PIT 8254 (1000 Гц) и клавиатура PS/2 (IRQ1) */
    pit_initialize(PIT_TARGET_FREQUENCY_HZ);
    keyboard_initialize();

    /* Планировщик вытесняющих потоков ядра */
    sched_initialize();
    spawn_demo_threads();

    /* Запуск интерактивной командной оболочки ядра (ksh) */
    shell_initialize();

    kprintf("[OK] Monolith Kernel: Step 8 Interactive OS ready\n");

    /* Главный поток переходит в режим ожидания (idle loop) */
    while (true) {
        sched_yield();
    }
}
