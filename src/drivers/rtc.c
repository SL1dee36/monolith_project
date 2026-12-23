#include "drivers/rtc.h"

#include "arch/io.h"
#include "idt/idt.h"

#include <stddef.h>

#define CMOS_ADDRESS_PORT 0x70
#define CMOS_DATA_PORT 0x71

#define RTC_REG_SECONDS 0x00
#define RTC_REG_MINUTES 0x02
#define RTC_REG_HOURS 0x04
#define RTC_REG_DAY 0x07
#define RTC_REG_MONTH 0x08
#define RTC_REG_YEAR 0x09
#define RTC_REG_STATUS_A 0x0A
#define RTC_REG_STATUS_B 0x0B

#define RTC_UPDATE_IN_PROGRESS 0x80
#define RTC_BINARY_MODE 0x04
#define RTC_24_HOUR_MODE 0x02
#define RTC_PM_FLAG 0x80

#define RTC_BASE_YEAR 2000u
#define RTC_MAX_ATTEMPTS 128u

typedef struct {
    uint8_t second;
    uint8_t minute;
    uint8_t hour;
    uint8_t day;
    uint8_t month;
    uint8_t year;
    uint8_t status_b;
} rtc_raw_t;

/*
 * Текущая конфигурация ядра предполагает,
 * что NMI разрешены.
 */
static uint8_t cmos_read(uint8_t reg) {
    outb(reg & 0x7Fu, CMOS_ADDRESS_PORT);

    return inb(CMOS_DATA_PORT);
}

static bool rtc_update_in_progress(void) {
    return (cmos_read(RTC_REG_STATUS_A) & RTC_UPDATE_IN_PROGRESS) != 0;
}

static bool rtc_read_raw(rtc_raw_t *raw) {
    if (rtc_update_in_progress()) {
        return false;
    }

    raw->second = cmos_read(RTC_REG_SECONDS);
    raw->minute = cmos_read(RTC_REG_MINUTES);
    raw->hour = cmos_read(RTC_REG_HOURS);

    raw->day = cmos_read(RTC_REG_DAY);
    raw->month = cmos_read(RTC_REG_MONTH);
    raw->year = cmos_read(RTC_REG_YEAR);

    raw->status_b = cmos_read(RTC_REG_STATUS_B);

    return !rtc_update_in_progress();
}

static bool rtc_raw_equal(const rtc_raw_t *a, const rtc_raw_t *b) {
    return a->second == b->second && a->minute == b->minute && a->hour == b->hour &&
           a->day == b->day && a->month == b->month && a->year == b->year &&
           a->status_b == b->status_b;
}

static uint8_t bcd_to_binary(uint8_t value) {
    return (uint8_t)((value & 0x0Fu) + ((value >> 4) * 10u));
}

static bool bcd_is_valid(uint8_t value) {
    return (value & 0x0Fu) <= 9u && (value >> 4) <= 9u;
}

static bool rtc_is_leap_year(uint16_t year) {
    return year % 4u == 0 && (year % 100u != 0 || year % 400u == 0);
}

static uint8_t rtc_days_in_month(uint16_t year, uint8_t month) {
    static const uint8_t days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};

    if (month < 1 || month > 12) {
        return 0;
    }

    if (month == 2 && rtc_is_leap_year(year)) {
        return 29;
    }

    return days[month - 1];
}

static bool rtc_decode(rtc_raw_t raw, rtc_datetime_t *datetime) {
    bool binary_mode = (raw.status_b & RTC_BINARY_MODE) != 0;

    bool mode_24h = (raw.status_b & RTC_24_HOUR_MODE) != 0;

    bool pm = false;

    if (!mode_24h) {
        pm = (raw.hour & RTC_PM_FLAG) != 0;
        raw.hour &= 0x7Fu;
    }

    if (!binary_mode) {
        if (!bcd_is_valid(raw.second) || !bcd_is_valid(raw.minute) || !bcd_is_valid(raw.hour) ||
            !bcd_is_valid(raw.day) || !bcd_is_valid(raw.month) || !bcd_is_valid(raw.year)) {
            return false;
        }

        raw.second = bcd_to_binary(raw.second);
        raw.minute = bcd_to_binary(raw.minute);
        raw.hour = bcd_to_binary(raw.hour);

        raw.day = bcd_to_binary(raw.day);
        raw.month = bcd_to_binary(raw.month);
        raw.year = bcd_to_binary(raw.year);
    }

    if (!mode_24h) {
        if (raw.hour < 1 || raw.hour > 12) {
            return false;
        }

        raw.hour = (uint8_t)(raw.hour % 12u + (pm ? 12u : 0u));
    }

    if (raw.year > 99) {
        return false;
    }

    uint16_t year = (uint16_t)(RTC_BASE_YEAR + raw.year);

    if (raw.second > 59 || raw.minute > 59 || raw.hour > 23 || raw.month < 1 || raw.month > 12 ||
        raw.day < 1 || raw.day > rtc_days_in_month(year, raw.month)) {
        return false;
    }

    datetime->year = year;
    datetime->month = raw.month;
    datetime->day = raw.day;

    datetime->hour = raw.hour;
    datetime->minute = raw.minute;
    datetime->second = raw.second;

    return true;
}

bool rtc_read_datetime(rtc_datetime_t *datetime) {
    if (datetime == NULL) {
        return false;
    }

    rtc_raw_t first;
    rtc_raw_t second;

    for (unsigned int attempt = 0; attempt < RTC_MAX_ATTEMPTS; attempt++) {

        bool was_enabled = interrupts_are_enabled();

        interrupts_disable();

        bool stable =
            rtc_read_raw(&first) && rtc_read_raw(&second) && rtc_raw_equal(&first, &second);

        if (was_enabled) {
            interrupts_enable();
        }

        if (stable) {
            return rtc_decode(second, datetime);
        }
    }

    return false;
}
