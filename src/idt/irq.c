/**
 * @file irq.c
 * @brief Реализация диспетчера аппаратных прерываний (`irq_init`, `irq_register`, `irq_dispatch`).
 *
 * @details
 * Зачем нужен этот файл:
 *   Связывает таблицу прерываний процессора (`idt.c`) с контроллером прерываний (`pic.c`).
 *   Хранит таблицу из 16 указателей на обработчики драйверов (`irq_handlers[]`) и
 *   обеспечивает безопасную маршрутизацию аппаратных прерываний.
 *
 * Как это работает:
 *   - `irq_init()` отключает прерывания (`cli`), очищает массив `irq_handlers`, регистрирует
 *     `irq_dispatch()` в IDT на векторы `0x20..0x2F` и запускает `pic_init()`.
 *   - `irq_register()` безопасно (с временным отключением прерываний, чтобы избежать гонки
 *     с уже приходящими IRQ) записывает обработчик драйвера в `irq_handlers[irq]`.
 *   - `irq_dispatch()` вычисляет номер `irq = frame->vector - PIC_MASTER_VECTOR`, отсеивает
 *     ложные прерывания (`pic_is_spurious`), вызывает обработчик драйвера, а если обработчик
 *     не назначен — печатает предупреждение в `COM1` и сам отправляет `pic_eoi(irq)`, чтобы
 *     шина прерываний не «зависла».
 *
 * Словарь терминов для разработчика:
 *   - **Критическая секция (`cli`/`sti`)**: участок кода, во время выполнения которого
 *     прерывания запрещены, чтобы обработчик прерывания не прочитал наполовину изменённую
 *     переменную.
 *   - **Зависание шины PIC без EOI**: пока контроллер PIC не получит команду EOI, он
 *     считает, что текущее прерывание всё ещё обрабатывается, и блокирует все следующие
 *     прерывания с тем же или более низким приоритетом.
 */

#include "idt/irq.h"

#include "idt/idt.h"
#include "idt/pic.h"
#include "lib/conv.h"

_Static_assert(IRQ_LINE_COUNT == PIC_IRQ_COUNT, "IRQ line count mismatch");

static isr_handler_t irq_handlers[IRQ_LINE_COUNT];

static void irq_print_unhandled(uint8_t irq) {
    char buf[CONV_DEC_STR_MAX];

    serial_print("[WARN] Unhandled IRQ ");
    if (conv_u64_to_dec((uint64_t)irq, buf, sizeof(buf)) > 0U) {
        serial_print(buf);
    }
    serial_print("\n");
}

void irq_init(void) {
    interrupts_disable();

    for (uint8_t irq = 0U; irq < IRQ_LINE_COUNT; ++irq) {
        irq_handlers[irq] = NULL;
        idt_register_handler((uint8_t)(PIC_MASTER_VECTOR + irq), irq_dispatch);
    }

    pic_init();
}

bool irq_register(uint8_t irq, isr_handler_t handler) {
    if (irq >= IRQ_LINE_COUNT) {
        return false;
    }

    bool interrupts_were_enabled = interrupts_are_enabled();
    interrupts_disable();
    irq_handlers[irq] = handler;
    if (interrupts_were_enabled) {
        interrupts_enable();
    }

    return true;
}

bool irq_enable(uint8_t irq) {
    if (irq >= IRQ_LINE_COUNT) {
        return false;
    }
    return pic_set_mask(irq, false);
}

bool irq_disable(uint8_t irq) {
    if (irq >= IRQ_LINE_COUNT) {
        return false;
    }
    return pic_set_mask(irq, true);
}

bool irq_eoi(uint8_t irq) {
    if (irq >= IRQ_LINE_COUNT) {
        return false;
    }
    return pic_eoi(irq);
}

void irq_dispatch(interrupt_frame_t *frame) {
    if (frame == NULL) {
        return;
    }

    if (frame->vector < PIC_MASTER_VECTOR ||
        frame->vector >= (uint64_t)PIC_MASTER_VECTOR + IRQ_LINE_COUNT) {
        return;
    }

    uint8_t irq = (uint8_t)(frame->vector - PIC_MASTER_VECTOR);

    if (pic_is_spurious(irq)) {
        if (irq == 15U) {
            pic_eoi_master();
        }
        return;
    }

    if (irq_handlers[irq] != NULL) {
        irq_handlers[irq](frame);
        return;
    }

    irq_print_unhandled(irq);
    (void)pic_eoi(irq);
}
