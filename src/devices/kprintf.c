#include "devices/kprintf.h"
#include "devices/serial.h"

#include <stdbool.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#define NUMBER_BUFFER_SIZE 32u

typedef enum {
    LENGTH_DEFAULT,
    LENGTH_LONG,
    LENGTH_LONG_LONG,
    LENGTH_SIZE
} format_length_t;

void kputc(char c) {
    if (c == '\n') {
        (void)serial_putc(COM1, '\r');
    }

    (void)serial_putc(COM1, c);
}

void kprint(const char *str) {
    if (str == NULL) {
        str = "(null)";
    }

    while (*str != '\0') {
        kputc(*str++);
    }
}

static void print_unsigned(
    uint64_t value,
    unsigned int base,
    bool uppercase
) {
    const char *digits =
        uppercase
            ? "0123456789ABCDEF"
            : "0123456789abcdef";

    char buffer[NUMBER_BUFFER_SIZE];
    size_t count = 0;

    do {
        buffer[count++] = digits[value % base];
        value /= base;
    } while (value != 0);

    while (count != 0) {
        kputc(buffer[--count]);
    }
}

static void print_signed(int64_t value) {
    uint64_t magnitude;

    if (value < 0) {
        kputc('-');

        magnitude =
            (uint64_t)(-(value + 1)) + 1u;
    } else {
        magnitude = (uint64_t)value;
    }

    print_unsigned(magnitude, 10, false);
}

static uint64_t read_unsigned(
    va_list *args,
    format_length_t length
) {
    switch (length) {
        case LENGTH_LONG:
            return va_arg(*args, unsigned long);

        case LENGTH_LONG_LONG:
            return va_arg(*args, unsigned long long);

        case LENGTH_SIZE:
            return va_arg(*args, size_t);

        default:
            return va_arg(*args, unsigned int);
    }
}

static int64_t read_signed(
    va_list *args,
    format_length_t length
) {
    switch (length) {
        case LENGTH_LONG:
            return va_arg(*args, long);

        case LENGTH_LONG_LONG:
            return va_arg(*args, long long);

        case LENGTH_SIZE:
            /*
             * На System V AMD64 ptrdiff_t является
             * знаковым типом той же ширины, что size_t.
             */
            return va_arg(*args, ptrdiff_t);

        default:
            return va_arg(*args, int);
    }
}

static bool dispatch_specifier(
    char specifier,
    format_length_t length,
    va_list *args
) {
    switch (specifier) {
        case 'd':
        case 'i':
            print_signed(
                read_signed(args, length)
            );
            return true;

        case 'u':
            print_unsigned(
                read_unsigned(args, length),
                10,
                false
            );
            return true;

        case 'x':
        case 'X':
            print_unsigned(
                read_unsigned(args, length),
                16,
                specifier == 'X'
            );
            return true;

        case 's':
            if (length != LENGTH_DEFAULT) {
                return false;
            }

            kprint(va_arg(*args, const char *));
            return true;

        case 'c':
            if (length != LENGTH_DEFAULT) {
                return false;
            }

            kputc((char)va_arg(*args, int));
            return true;

        case 'p': {
            if (length != LENGTH_DEFAULT) {
                return false;
            }

            void *pointer = va_arg(*args, void *);

            kprint("0x");

            print_unsigned(
                (uint64_t)(uintptr_t)pointer,
                16,
                false
            );

            return true;
        }

        case '%':
            if (length != LENGTH_DEFAULT) {
                return false;
            }

            kputc('%');
            return true;

        default:
            return false;
    }
}

void kprintf(const char *format, ...) {
    if (format == NULL) {
        return;
    }

    va_list args;
    va_start(args, format);

    while (*format != '\0') {
        if (*format != '%') {
            kputc(*format++);
            continue;
        }

        const char *begin = ormat++;

        format_length_t length = LENGTH_DEFAULT;

        if (*format == 'l') {
            format++;
            length = LENGTH_LONG;

            if (*format == 'l') {
                format++;
                length = LENGTH_LONG_LONG;
            }
        } else if (*format == 'z') {
            format++;
            length = LENGTH_SIZE;
        }

        if (*format == '\0') {
            while (begin < format) {
                kputc(*begin++);
            }
            break;
        }

        if (!dispatch_specifier(
                *format,
                length,
                &args
            )) {
            /*
             * Неподдерживаемый формат выводим
             * буквально и прекращаем форматирование:
             * тип следующих аргументов неизвестен.
             */
            while (begin <= format) {
                kputc(*begin++);
            }

            kprint(format + 1);
            break;
        }

        format++;
    }

    va_end(args);
}


