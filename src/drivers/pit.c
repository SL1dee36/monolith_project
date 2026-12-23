/**
 * @file pit.c
 * @brief Реализация драйвера таймера PIT (8253/8254, канал 0, IRQ0).
 *
 * @details
 * Зачем нужен этот файл:
 *   Настраивает канал 0 контроллера PIT через порты `0x43` (командный регистр) и `0x40`
 *   (счётчик канала 0), инкрементирует счётчик `ticks` на каждом прерывании IRQ0 и
 *   реализует вычисление аптайма и блокирующее ожидание `sleep_ms()`.
 *
 * Как это работает:
 *   - `pit_init(hz)` вычисляет 16-битный делитель `divisor = 1193182 / hz`, отправляет
 *     команду `0x36` (канал 0, запись младшего затем старшего байта, режим 3, двоичный
 *     счёт), записывает два байта делителя в порт `0x40`, регистрирует `pit_irq_handler`
 *     и размаскирует `IRQ0`.
 *   - `sleep_ms(ms)` вычисляет целевой тик и ждёт в цикле с инструкцией `hlt` (процессор
 *     спит между тиками, не нагружая CPU пустым циклом), пока `ticks` не достигнет цели.
 *     Вызывать `sleep_ms()` из обработчика прерываний запрещено (при выключенных прерываниях
 *     `ticks` никогда не вырастет — это проверяется через `kernel_panic`).
 *
 * Словарь терминов для разработчика:
 *   - **Опорная частота `1193182` Гц**: историческая частота кварца IBM PC (ровно 1/3 от
 *     частоты цветовой поднесущей NTSC).
 *   - **Делитель `65536` -> `0`**: поскольку счётчик 16-битный (`0..65535`), аппаратное
 *     значение `0` трактуется чипом как `65536`.
 */

#include "drivers/pit.h"

#include "arch/io.h"
#include "idt/idt.h"
#include "idt/pic.h"

#include <stddef.h>

#define PIT_BASE_FREQUENCY 1193182u

#define PIT_CHANNEL0_PORT 0x40
#define PIT_COMMAND_PORT 0x43

#define PIT_MODE3_COMMAND 0x36

#define PIT_IRQ 0
#define PIT_MIN_DIVISOR 2u
#define PIT_MAX_DIVISOR 65536u

#define MS_PER_SECOND 1000u

static volatile uint64_t ticks = 0;
static uint32_t pit_divisor = 0;

/* Обработчик аппаратного прерывания IRQ0. */
static void pit_irq_handler(interrupt_frame_t *frame) {
    (void)frame;

    ticks++;

    pic_eoi(PIT_IRQ);
}

bool pit_init(uint32_t hz) {
    if (hz == 0) {
        return false;
    }

    if (interrupts_are_enabled()) {
        return false;
    }

    uint32_t divisor = (uint32_t)(((uint64_t)PIT_BASE_FREQUENCY + hz / 2u) / hz);

    if (divisor < PIT_MIN_DIVISOR || divisor > PIT_MAX_DIVISOR) {
        return false;
    }

    pic_set_mask(PIT_IRQ, true);

    ticks = 0;
    pit_divisor = divisor;

    idt_register_handler((uint8_t)(PIC_MASTER_VECTOR + PIT_IRQ), pit_irq_handler);

    outb(PIT_MODE3_COMMAND, PIT_COMMAND_PORT);

    /*
     * Делитель 65536 кодируется аппаратным
     * значением 0.
     */
    outb((uint8_t)(divisor & 0xFF), PIT_CHANNEL0_PORT);

    outb((uint8_t)((divisor >> 8) & 0xFF), PIT_CHANNEL0_PORT);

    pic_set_mask(PIT_IRQ, false);

    return true;
}

uint64_t timer_get_ticks(void) {
    return ticks;
}

uint64_t timer_get_uptime_ms(void) {
    if (pit_divisor == 0) {
        return 0;
    }

    uint64_t current_ticks = timer_get_ticks();

    uint64_t quotient = current_ticks / PIT_BASE_FREQUENCY;

    uint64_t remainder = current_ticks % PIT_BASE_FREQUENCY;

    uint64_t scale = (uint64_t)pit_divisor * MS_PER_SECOND;

    return quotient * scale + (remainder * scale) / PIT_BASE_FREQUENCY;
}

void sleep_ms(uint32_t ms) {
    if (ms == 0) {
        return;
    }

    if (pit_divisor == 0 || !interrupts_are_enabled()) {
        kernel_panic("PIT sleep: invalid timer state", NULL);
        return;
    }

    uint64_t numerator = (uint64_t)ms * PIT_BASE_FREQUENCY;

    uint64_t denominator = (uint64_t)pit_divisor * MS_PER_SECOND;

    /*
     * Округление вверх с дополнительным тиком:
     * ожидание может начаться в середине периода.
     */
    uint64_t ticks_to_wait = (numerator + denominator - 1) / denominator + 1;

    uint64_t start = timer_get_ticks();

    for (;;) {
        __asm__ volatile("cli" ::: "memory");

        if (timer_get_ticks() - start >= ticks_to_wait) {
            __asm__ volatile("sti" ::: "memory");
            break;
        }

        /*
         * Не допускаем гонку между проверкой
         * условия и переходом в ожидание.
         */
        __asm__ volatile("sti; hlt" ::: "memory");
    }
}
