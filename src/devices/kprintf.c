/**
 * @file kprintf.c
 * @brief Реализация форматированного вывода ядра (`kputc`, `kprint`, `kprintf`).
 *
 * @details
 * Зачем нужен этот файл:
 *   Реализует парсер строки формата `printf` и маршрутизацию каждого символа в устройства
 *   вывода ядра без использования динамической памяти (`kmalloc`) — вся конвертация чисел
 *   происходит в небольшом стековом буфере `NUMBER_BUFFER_SIZE`, благодаря чему `kprintf`
 *   работает на самых ранних этапах загрузки (ещё до инициализации PMM, VMM и кучи).
 *
 * Как это работает:
 *   - `kputc(char c)` отправляет символ в `COM1` (автоматически добавляя `\r` перед `\n`
 *     для корректного переноса строки в UART-терминалах), а если `terminal_is_initialized()`
 *     возвращает `true`, дублирует символ на графический экран.
 *   - `kprintf()` разбирает спецификаторы (`%`, флаги, ширину, модификаторы `l`/`ll`/`z`),
 *     извлекает аргументы через `va_list` (`<stdarg.h>`) и преобразует числа в нужную
 *     систему счисления (10 или 16) с выравниванием пробелами или нулями.
 *
 * Словарь терминов для разработчика:
 *   - **`\r\n` (CRLF)**: последовательность возврата каретки и перевода строки, которую
 *     требуют последовательные терминалы (UART) для перехода в начало новой строки.
 *   - **`va_list` / `va_start` / `va_arg` / `va_end`**: макросы стандарта C для перебора
 *     переменного числа аргументов функции.
 */

#include "devices/kprintf.h"
#include "devices/serial.h"
#include "drivers/terminal.h"

#include <stdbool.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#define NUMBER_BUFFER_SIZE 32u
#define MAX_FIELD_WIDTH 1024u

typedef enum { LENGTH_DEFAULT, LENGTH_LONG, LENGTH_LONG_LONG, LENGTH_SIZE } format_length_t;

typedef struct {
    format_length_t length;
    size_t width;
    bool zero_pad;
} format_options_t;

void kputc(char c) {
    /* Последовательный вывод. */
    if (c == '\n') {
        (void)serial_putc(COM1, '\r');
    }

    (void)serial_putc(COM1, c);

    /* Графический вывод. */
    if (terminal_is_initialized()) {
        terminal_putc(c);
    }
}

void kprint(const char *str) {
    if (str == NULL) {
        str = "(null)";
    }

    while (*str != '\0') {
        kputc(*str++);
    }
}

static size_t string_length(const char *str) {
    size_t length = 0;

    while (str[length] != '\0') {
        length++;
    }

    return length;
}

static void print_padding(char c, size_t count) {
    while (count != 0) {
        kputc(c);
        count--;
    }
}

static void print_string(const char *str, format_options_t options) {
    if (str == NULL) {
        str = "(null)";
    }

    size_t length = string_length(str);

    if (options.width > length) {
        print_padding(' ', options.width - length);
    }

    kprint(str);
}

static void print_number(uint64_t value, unsigned int base, bool uppercase, const char *prefix,
                         format_options_t options) {
    const char *digits = uppercase ? "0123456789ABCDEF" : "0123456789abcdef";

    char buffer[NUMBER_BUFFER_SIZE];
    size_t count = 0;

    do {
        buffer[count++] = digits[value % base];
        value /= base;
    } while (value != 0);

    size_t prefix_length = prefix != NULL ? string_length(prefix) : 0;

    size_t total_length = count + prefix_length;

    size_t padding = options.width > total_length ? options.width - total_length : 0;

    /*
     * При заполнении пробелами знак и префикс
     * выводятся после отступа.
     */
    if (!options.zero_pad) {
        print_padding(' ', padding);
    }

    if (prefix != NULL) {
        kprint(prefix);
    }

    /*
     * При заполнении нулями знак и префикс
     * должны находиться перед нулями.
     */
    if (options.zero_pad) {
        print_padding('0', padding);
    }

    while (count != 0) {
        kputc(buffer[--count]);
    }
}

static void print_unsigned(uint64_t value, unsigned int base, bool uppercase,
                           format_options_t options) {
    print_number(value, base, uppercase, NULL, options);
}

static void print_signed(int64_t value, format_options_t options) {
    if (value < 0) {
        /*
         * Корректно работает даже для INT64_MIN.
         */
        uint64_t magnitude = (uint64_t)(-(value + 1)) + 1u;

        print_number(magnitude, 10, false, "-", options);
    } else {
        print_unsigned((uint64_t)value, 10, false, options);
    }
}

static uint64_t read_unsigned(va_list *args, format_length_t length) {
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

static int64_t read_signed(va_list *args, format_length_t length) {
    switch (length) {
        case LENGTH_LONG:
            return va_arg(*args, long);

        case LENGTH_LONG_LONG:
            return va_arg(*args, long long);

        case LENGTH_SIZE:
            return va_arg(*args, ptrdiff_t);

        default:
            return va_arg(*args, int);
    }
}

static bool dispatch_specifier(char specifier, format_options_t options, va_list *args) {
    switch (specifier) {
        case 'd':
        case 'i':
            print_signed(read_signed(args, options.length), options);
            return true;

        case 'u':
            print_unsigned(read_unsigned(args, options.length), 10, false, options);
            return true;

        case 'x':
        case 'X':
            print_unsigned(read_unsigned(args, options.length), 16, specifier == 'X', options);
            return true;

        case 's':
            if (options.length != LENGTH_DEFAULT) {
                return false;
            }

            print_string(va_arg(*args, const char *), options);

            return true;

        case 'c':
            if (options.length != LENGTH_DEFAULT) {
                return false;
            }

            if (options.width > 1) {
                print_padding(' ', options.width - 1);
            }

            kputc((char)va_arg(*args, int));

            return true;

        case 'p': {
            if (options.length != LENGTH_DEFAULT) {
                return false;
            }

            void *pointer = va_arg(*args, void *);

            print_number((uint64_t)(uintptr_t)pointer, 16, false, "0x", options);

            return true;
        }

        case '%':
            if (options.length != LENGTH_DEFAULT || options.width != 0 || options.zero_pad) {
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

        const char *begin = format++;

        format_options_t options = {.length = LENGTH_DEFAULT, .width = 0, .zero_pad = false};

        /* Флаг заполнения нулями. */
        if (*format == '0') {
            options.zero_pad = true;
            format++;
        }

        /* Чтение ширины поля. */
        while (*format >= '0' && *format <= '9') {
            size_t digit = (size_t)(*format - '0');

            /*
             * Ограничиваем ширину поля и защищаем
             * вычисление от переполнения.
             */
            if (options.width > (MAX_FIELD_WIDTH - digit) / 10u) {

                options.width = MAX_FIELD_WIDTH;
            } else {
                options.width = options.width * 10u + digit;
            }

            format++;
        }

        /* Модификаторы длины. */
        if (*format == 'l') {
            format++;
            options.length = LENGTH_LONG;

            if (*format == 'l') {
                format++;
                options.length = LENGTH_LONG_LONG;
            }
        } else if (*format == 'z') {
            format++;
            options.length = LENGTH_SIZE;
        }

        /* Незавершённый спецификатор. */
        if (*format == '\0') {
            while (begin < format) {
                kputc(*begin++);
            }

            break;
        }

        if (!dispatch_specifier(*format, options, &args)) {
            /*
             * Неизвестный формат выводим буквально.
             * Дальнейшие аргументы не извлекаем.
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
