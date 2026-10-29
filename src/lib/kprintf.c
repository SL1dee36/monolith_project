#include "lib/kprintf.h"
#include "drivers/serial.h"
#include "drivers/console.h"

void console_put_char(char character_to_output) {
    serial_write_byte(SERIAL_COM1_BASE_PORT, (uint8_t)character_to_output);
    if (console_is_initialized()) {
        console_write_char(character_to_output);
    }
}

void console_put_string(const char *null_terminated_string) {
    if (null_terminated_string == NULL) {
        return;
    }
    while (*null_terminated_string != '\0') {
        console_put_char(*null_terminated_string);
        null_terminated_string++;
    }
}

void console_print_hexadecimal(uint64_t hexadecimal_value) {
    static const char hex_digits[] = "0123456789abcdef";
    char digits_reversed[16];
    size_t digit_count = 0;

    if (hexadecimal_value == 0) {
        console_put_char('0');
        return;
    }
    while (hexadecimal_value > 0) {
        digits_reversed[digit_count++] = hex_digits[hexadecimal_value & 0xF];
        hexadecimal_value >>= 4;
    }
    while (digit_count > 0) {
        console_put_char(digits_reversed[--digit_count]);
    }
}

void console_print_pointer(const void *pointer_address) {
    console_put_string("0x");
    console_print_hexadecimal((uint64_t)pointer_address);
}

void console_print_unsigned(uint64_t unsigned_value) {
    char digits_reversed[21];
    size_t digit_count = 0;

    if (unsigned_value == 0) {
        console_put_char('0');
        return;
    }
    while (unsigned_value > 0) {
        digits_reversed[digit_count++] = (char)('0' + (unsigned_value % 10));
        unsigned_value /= 10;
    }
    while (digit_count > 0) {
        console_put_char(digits_reversed[--digit_count]);
    }
}

void console_print_signed(int64_t signed_value) {
    if (signed_value < 0) {
        console_put_char('-');
        console_print_unsigned((uint64_t)(-signed_value));
        return;
    }
    console_print_unsigned((uint64_t)signed_value);
}

static void format_dispatch_specifier(char specifier, va_list *arguments) {
    if (specifier == 's') {
        const char *string_value = va_arg(*arguments, const char *);
        console_put_string(string_value != NULL ? string_value : "(null)");
    } else if (specifier == 'd' || specifier == 'i') {
        console_print_signed(va_arg(*arguments, int64_t));
    } else if (specifier == 'u') {
        console_print_unsigned(va_arg(*arguments, uint64_t));
    } else if (specifier == 'x') {
        console_print_hexadecimal(va_arg(*arguments, uint64_t));
    } else if (specifier == 'p') {
        console_print_pointer(va_arg(*arguments, const void *));
    } else if (specifier == 'c') {
        console_put_char((char)va_arg(*arguments, int));
    } else if (specifier == '%') {
        console_put_char('%');
    }
}

void kprintf(const char *format_string, ...) {
    if (format_string == NULL) {
        return;
    }
    va_list arguments;
    va_start(arguments, format_string);
    for (size_t index = 0; format_string[index] != '\0'; index++) {
        if (format_string[index] == '%' && format_string[index + 1] != '\0') {
            index++;
            format_dispatch_specifier(format_string[index], &arguments);
            continue;
        }
        console_put_char(format_string[index]);
    }
    va_end(arguments);
}
