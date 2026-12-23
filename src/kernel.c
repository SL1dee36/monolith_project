#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <limine.h>

#include "limine_reqs.h"
#include "arch/acpi.h"
#include "gdt/gdt.h"
#include "idt/idt.h"
#include "drivers/keyboard.h"
#include "mm/memmap.h"
#include "mm/pmm.h"
#include "mm/heap.h"
#include "mm/vmm.h"

#include "devices/serial.h"
#include "idt/pic.h"
#include "devices/kprintf.h"

#include "drivers/rtc.h"
#include "drivers/framebuffer.h"
#include "drivers/terminal.h"

/**
 * @brief
 *  Вызывает полную и необратимую остановку процессора (Halt and Catch Fire).
 *
 * @details
 *  Функция навсегда останавливает выполнение текущего процессорного ядра.
 *  Сначала она запрещает маскируемые аппаратные прерывания с помощью инструкции `cli`,
 *  а затем переводит процессор в режим энергосбережения `hlt` внутри бесконечного цикла.
 *  Поскольку прерывания отключены, процессор не сможет выйти из состояния `hlt`.
 *
 * @warning
 *  Вызов этой функции является блокирующим и необратимым. Выход из нее
 *  невозможен. Восстановить работу системы можно только через жесткий
 *  аппаратный сброс (Reset), срабатывание сторожевого таймера (Watchdog)
 *  или немаскируемое прерывание (NMI), если оно настроено.
 *
 * @note
 *  Применяется в критических ситуациях (например, Kernel Panic), когда
 *  дальнейшая работа системы невозможна или опасна.
 */
static void hcf(void) {
    // Отключаем прерывания (cli) и вводим процессор в вечный сон (hlt)
    __asm__ volatile("cli");
    for (;;) {
        __asm__ volatile("hlt");
    }
}

/**
 * @brief Переводит процессор в режим ожидания прерываний.
 *
 */
static void idle(void) {
    for (;;) {
        __asm__ volatile("hlt");
    }
}

void kmain(void);

/**
 * @brief
 *  Главная точка входа в ядро (Kernel Main).
 * @details
 *  Функция вызывается сразу после того, как загрузчик (Bootloader) передает
 *  управление ядру. Выполняет базовую низкоуровневую инициализацию системы,
 *  необходимую для дальнейшей работы монолитного ядра.
 *
 * @attention
 *  Функция не должна возвращать управление. В конце выполнения
 *  ядро включает прерывания и переходит в режим ожидания idle().
 */
void kmain(void) {
    // Проверяем, понял ли загрузчик нашу ревизию протокола
    if (LIMINE_BASE_REVISION_SUPPORTED == false) {
        hcf();
    }

    // Сначала своя GDT: IDT ссылается на её селектор кода (0x08),
    // и исключение до перехода на нашу таблицу попало бы в чужой сегмент.
    gdt_init();

    serial_config_t serial_config = {.baud_rate = 115200u,
                                     .data_bits = SERIAL_DATA_8B,
                                     .stop_bits = SERIAL_STOP_1B,
                                     .parity = SERIAL_PARITY_NONE};

    if (serial_init(COM1, serial_config) != SIO_OK) {
        kernel_panic("COM1 initialization failed", NULL);
    }

    idt_init();
    pic_init();
    kprintf("[OK] PIC: remapped, all IRQs masked\n");

    (void)memmap_init();
    memmap_print_summary();
    (void)pmm_init();
    pmm_print_summary();
    (void)vmm_init();
    vmm_print_summary();
    (void)acpi_init();
    acpi_print_summary();
    (void)heap_init();
    heap_print_summary();
    keyboard_init();

    if (!fb_init()) {
        kprint("[ERROR] Framebuffer initialization failed\n");
    } else if (!terminal_init()) {
        kprint("[ERROR] Terminal initialization failed\n");
    } else {
        kprintf("[OK] Framebuffer: %llux%llu\n", (unsigned long long)fb_get_width(),
                (unsigned long long)fb_get_height());

        kprint("[OK] Graphical terminal initialized\n");
    }

    kprint("[OK] Monolith kernel: ready\n");

    interrupts_enable();
    rtc_datetime_t datetime;

    if (rtc_read_datetime(&datetime)) {
        kprintf("[RTC] Date: %04u-%02u-%02u\n", (unsigned int)datetime.year,
                (unsigned int)datetime.month, (unsigned int)datetime.day);

        kprintf("[RTC] Time: %02u:%02u:%02u\n", (unsigned int)datetime.hour,
                (unsigned int)datetime.minute, (unsigned int)datetime.second);
    } else {
        kprint("[ERROR] RTC read failed\n");
    }

    // Тест невалидной инструкцией, я честно говоря лучшебы поиграл в майнкрафт нежеле вот это всё
    // __asm__ volatile ("ud2");

    idle();
}
