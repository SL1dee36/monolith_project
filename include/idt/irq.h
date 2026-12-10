/**
 * @file irq.h
 * @brief Публичный API диспетчеризации аппаратных прерываний IRQ0-IRQ15.
 *
 * IRQ-слой связывает номер линии PIC с обработчиком и инкапсулирует
 * преобразование номера линии в вектор IDT. После remap PIC линии
 * IRQ0-IRQ7 приходят на векторы 0x20-0x27, IRQ8-IRQ15 — на 0x28-0x2F.
 */
#ifndef MONOLITH_IDT_IRQ_H
#define MONOLITH_IDT_IRQ_H

#include <stdbool.h>
#include <stdint.h>

#include "idt/idt.h"

/** @brief Количество линий IRQ, обслуживаемых IRQ-слоем. */
#define IRQ_LINE_COUNT 16U

/**
 * @brief Инициализация IRQ.
 *
 * Выполняет remap PIC и маскирует все линии. Прерывания остаются
 * запрещёнными; вызывающий код должен зарегистрировать обработчики,
 * размаскировать нужные линии и только затем выполнить sti.
 *
 * @note Вызывать при запрещённых прерываниях, до первого sti.
 */
void irq_init(void);

/**
 * @brief Регистрирует обработчик для линии IRQ.
 *
 * @param irq     Номер линии IRQ (0 - IRQ_LINE_COUNT - 1).
 * @param handler Обработчик; NULL удаляет ранее зарегистрированный обработчик.
 *
 * @return true, если линия существует и обработчик записан; иначе false.
 *
 * @note Зарегистрированный обработчик сам обязан отправить EOI.
 *       Для незарегистрированной линии EOI отправляет irq_dispatch().
 */
bool irq_register(uint8_t irq, isr_handler_t handler);

/**
 * @brief Размаскирует линию IRQ и разрешает её доставку в PIC.
 *
 * Для IRQ8-IRQ15 каскадная линия IRQ2 размаскируется автоматически.
 *
 * @param irq Номер линии IRQ (0 - IRQ_LINE_COUNT - 1).
 * @return true, если линия существует и маска обновлена; иначе false.
 */
bool irq_enable(uint8_t irq);

/**
 * @brief Маскирует линию IRQ.
 *
 * @param irq Номер линии IRQ (0 - IRQ_LINE_COUNT - 1).
 * @return true, если линия существует и маска обновлена; иначе false.
 */
bool irq_disable(uint8_t irq);

/**
 * @brief Отправка EOI для линии IRQ.
 *
 * @param irq Номер линии IRQ (0 - IRQ_LINE_COUNT - 1).
 * @return true, если EOI отправлен; иначе false.
 */
bool irq_eoi(uint8_t irq);

/**
 * @brief Общий диспетчер аппаратных прерываний
 *
 * Зарегистрирован в качестве обработчика для векторов 0x20-0x2F. Перенаправляет прерывания в свои обработчики из irq_handlers. Для ложных
 * IRQ7/IRQ15 выполняет только необходимые действия с PIC. Для
 * незарегистрированного IRQ печатает предупреждение и отправляет EOI.
 *
 * @param frame Сохранённый процессором кадр прерывания.
 */
void irq_dispatch(interrupt_frame_t *frame);

#endif /* MONOLITH_IDT_IRQ_H */
