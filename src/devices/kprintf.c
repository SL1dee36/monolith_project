#include "devices/kprintf.h"
#include "devices/serial.h"
#include <stdbool.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#define MAX_PARAMETERS 64   /* Максимальное число "%" в строке аргументов */

static void kprintf_unsigned(uint64_t val, uint8_t base, bool uppercase) {
    const char *digits = uppercase ? "0123456789ABCDEF" : "0123456789abcdef";
    char buf[MAX_PARAMETERS];
    size_t count = 0;

    if (val == 0) {
        serial_putc(COM1, '0');
        return;
    }

    while (val > 0) {
        buf[count++] = digits[val % base];
        val /= base;
    }

    while (count > 0) {
        serial_putc(COM1, buf[--count]);
    }
}

static void kprintf_signed(int64_t val) {
    if (val < 0) {
        serial_putc(COM1, '-');
        /* Безопасный перевод даже для минимального значения INT64_MIN */
        uint64_t abs_val = (uint64_t)(-(val + 1)) + 1;
        kprintf_unsigned(abs_val, 10, false);
        return;
    }
    kprintf_unsigned((uint64_t)val, 10, false);
}

static void dispatch_specifier(char spec, bool is_long, va_list *args) {
    switch (spec) {
        case 's': {
            const char *s = va_arg(*args, const char *);
            serial_puts(COM1, s != NULL ? s : "(null)");
            break;
        }
        case 'd':
        case 'i': {
            int64_t val = is_long ? va_arg(*args, int64_t) : (int64_t)va_arg(*args, int);
            kprintf_signed(val);
            break;
        }
        case 'u': {
            uint64_t val = is_long ? va_arg(*args, uint64_t) : (uint64_t)va_arg(*args, unsigned int);
            kprintf_unsigned(val, 10, false);
            break;
        }
        case 'x': {
            uint64_t val = is_long ? va_arg(*args, uint64_t) : (uint64_t)va_arg(*args, unsigned int);
            kprintf_unsigned(val, 16, false);
            break;
        }
        case 'X': {
            uint64_t val = is_long ? va_arg(*args, uint64_t) : (uint64_t)va_arg(*args, unsigned int);
            kprintf_unsigned(val, 16, true);
            break;
        }
        case 'p': {
            uint64_t ptr = (uint64_t)va_arg(*args, const void *);
            serial_puts(COM1, "0x");
            kprintf_unsigned(ptr, 16, false);
            break;
        }
        case 'c': {
            char c = (char)va_arg(*args, int);
            serial_putc(COM1, c);
            break;
        }
        case '%': {
            serial_putc(COM1, '%');
            break;
        }
        default: {
            serial_putc(COM1, '%');
            if (is_long) {
                serial_putc(COM1, 'l');
            }
            serial_putc(COM1, spec);
            break;
        }
    }
}

void kprintf(const char *format, ...) {
    if (format == NULL) {
        return;
    }

    va_list args;
    va_start(args, format);

    for (size_t i = 0; format[i] != '\0'; i++) {
        if (format[i] == '%' && format[i + 1] != '\0') {
            i++;
            bool is_long = false;
            if (format[i] == 'l' && format[i + 1] != '\0') {
                is_long = true;
                i++;
            }
            dispatch_specifier(format[i], is_long, &args);
            continue;
        }
        serial_putc(COM1, format[i]);
    }

    va_end(args);
}

