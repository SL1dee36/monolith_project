#ifndef MONOLITH_DEVICES_RDTSC_H
#define MONOLITH_DEVICES_RDTSC_H

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Читает текущее значение Time Stamp Counter.
 *
 * @return 64-битное значение TSC.
 */
uint64_t rdtsc(void);

/**
 * @brief Проверяет поддержку инструкции RDTSCP.
 */
bool rdtscp_is_supported(void);

/**
 * @brief Читает TSC и значение IA32_TSC_AUX.
 *
 * @param aux Указатель для сохранения TSC_AUX
 *            или NULL.
 *
 * @return 64-битное значение TSC.
 *
 * @note Перед использованием необходимо проверить
 *       поддержку RDTSCP.
 */
uint64_t rdtscp(uint32_t *aux);

#endif /* MONOLITH_DEVICES_RDTSC_H */

