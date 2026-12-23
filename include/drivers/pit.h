#ifndef MONOLITH_DRIVERS_PIT_H
#define MONOLITH_DRIVERS_PIT_H

#include <stdbool.h>
#include <stdint.h>

/** @brief Частота таймера по умолчанию, Гц. */
#define PIT_DEFAULT_HZ 1000u

/**
 * @brief Инициализирует PIT channel 0 в режиме 3.
 *
 * @param hz Желаемая частота прерываний.
 * @return true при успехе.
 *
 * @note Вызывать после idt_init(),
 *       до включения прерываний.
 */
bool pit_init(uint32_t hz);

/**
 * @brief Возвращает количество обработанных тиков
 *        с момента инициализации PIT.
 */
uint64_t timer_get_ticks(void);

/**
 * @brief Приблизительно возвращает время работы
 *        таймера в миллисекундах.
 */
uint64_t timer_get_uptime_ms(void);

/**
 * @brief Приостанавливает текущий поток исполнения.
 *
 * @param ms Продолжительность ожидания в миллисекундах.
 *
 * @note PIT должен быть инициализирован.
 *       Маскируемые прерывания должны быть разрешены.
 *       Не вызывать из обработчика прерывания.
 */
void sleep_ms(uint32_t ms);

#endif /* MONOLITH_DRIVERS_PIT_H */

