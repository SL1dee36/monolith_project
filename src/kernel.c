#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <limine.h>

#include "limine_reqs.h"
#include "gdt/gdt.h"
#include "idt/idt.h"
#include "mm/memmap.h"
#include "mm/pmm.h"

#include "drivers/pit.h"
#include "drivers/keyboard.h"
#include "lib/conv.h"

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
 *
 * @return
 *  void
 */
static void hcf(void) {
    // Отключаем прерывания (cli) и вводим процессор в вечный сон (hlt)
    __asm__ volatile("cli");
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
 *  ядро намеренно останавливается через вызов функции hcf().
 *
 * @return
 *  void
 */
void kmain(void) {
    // Проверяем поддержку протокола Limine.
    if (LIMINE_BASE_REVISION_SUPPORTED == false) {
        hcf();
    }

    interrupts_disable();

    gdt_init();
    idt_init();

    (void)memmap_init();
    memmap_print_summary();

    (void)pmm_init();
    pmm_print_summary();

    serial_print("[OK] Monolith kernel: ready\n");

    // Инициализация аппаратного таймера.
    if (!pit_init(PIT_DEFAULT_HZ)) {
        serial_print("[ERROR] PIT initialization failed\n");
        hcf();
    }

    serial_print("[OK] PIT initialized at 1000 Hz\n");

    // Инициализация клавиатуры для проверки IRQ1.
    keyboard_init();

    serial_print("[OK] Keyboard initialized\n");

    // Разрешаем аппаратные прерывания.
    interrupts_enable();

    serial_print("[OK] Interrupts enabled\n");
    serial_print("[TEST] Starting PIT test\n");

    char buffer[CONV_DEC_STR_MAX];

    for (;;) {
        sleep_ms(1000);

        conv_u64_to_dec(
            timer_get_ticks(),
            buffer,
            sizeof(buffer)
        );

        serial_print("[PIT] Ticks: ");
        serial_print(buffer);
        serial_print("\n");

        // Проверяем, что IRQ1 продолжает работать.
        while (keyboard_has_data()) {
            int ch = keyboard_getchar();

            if (ch >= 0 && ch <= 255) {
                char key[2] = {(char)ch, '\0'};

                serial_print("[KEYBOARD] ");
                serial_print(key);
                serial_print("\n");
            }
        }
    }
}
