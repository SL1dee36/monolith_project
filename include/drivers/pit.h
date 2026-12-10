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
 * @return true при успехе, false при некорректной частоте.
 *
 * @note Вызывать после idt_init(), до включения прерываний.
 */
bool pit_init(uint32_t hz);

/**
 * @brief Возвращает количество тиков с момента инициализации PIT.
 */
uint64_t timer_get_ticks(void);

/**
 * @brief Приостанавливает выполнение на заданное число миллисекунд.
 *
 * @param ms Продолжительность ожидания.
 *
 * @note PIT должен быть инициализирован, прерывания разрешены.
 */
void sleep_ms(uint32_t ms);

#endif /* MONOLITH_DRIVERS_PIT_H */
