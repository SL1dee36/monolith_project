#ifndef MONOLITH_DRIVERS_RTC_H
#define MONOLITH_DRIVERS_RTC_H

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Календарная дата и время RTC.
 */
typedef struct {
    uint16_t year;
    uint8_t month;
    uint8_t day;

    uint8_t hour;
    uint8_t minute;
    uint8_t second;
} rtc_datetime_t;

/**
 * @brief Читает текущую дату и время CMOS RTC.
 *
 * @param datetime Указатель на результирующую структуру.
 *
 * @return true при успешном чтении.
 *
 * @note Время возвращается в 24-часовом формате.
 *       Часовой пояс определяется настройками RTC.
 *       Поддерживаемый диапазон лет: 2000–2099.
 */
bool rtc_read_datetime(rtc_datetime_t *datetime);

#endif /* MONOLITH_DRIVERS_RTC_H */
