/**
 * @file conv.c
 * @brief Реализация преобразования 64-битных чисел в десятичные и шестнадцатеричные строки.
 *
 * @details
 * Зачем нужен этот файл:
 *   Переводит `uint64_t` и `int64_t` в ASCII-строки с использованием временного стекового
 *   буфера и проверкой достаточности места в целевом буфере.
 *
 * Как это работает:
 *   - `conv_digits_reverse()` получает цифры числа с конца (делением и остатком от
 *     деления на основание 10 или 16), а `conv_reverse_copy()` разворачивает их в
 *     правильном порядке.
 *   - В `conv_i64_to_dec()` модуль отрицательного числа вычисляется в беззнаковом типе
 *     `(uint64_t)0 - (uint64_t)value`: это избегает неопределённого поведения (UB) при
 *     инвертировании `INT64_MIN` (`-9223372036854775808`), так как его положительный
 *     модуль не помещается в знаковый `int64_t`.
 *
 * Словарь терминов для разработчика:
 *   - **UB (Undefined Behavior) с `INT64_MIN`**: в дополнительном коде минимальное
 *     знаковое число на 1 больше по модулю, чем максимальное положительное (`INT64_MAX`),
 *     поэтому `-INT64_MIN` в `int64_t` вызывает переполнение со знаком (UB в C).
 */

#include "lib/conv.h"

#define CONV_HEX_BASE 16
#define CONV_DEC_BASE 10

static const char conv_digits[] = "0123456789ABCDEF";

// Записывает цифры value по основанию base в buf в обратном порядке
// (младшая цифра первой) и возвращает их количество.
// Ноль отдаёт одну цифру '0', чтобы вызывающий не обрабатывал частный случай.
static size_t conv_digits_reverse(uint64_t value, unsigned base, char *buf) {
    size_t len = 0;

    do {
        buf[len++] = conv_digits[value % base];
        value /= base;
    } while (value != 0);

    return len;
}

// Разворачивает src (цифры в обратном порядке) в out в прямом порядке.
static void conv_reverse_copy(const char *src, size_t len, char *out) {
    for (size_t i = 0; i < len; i++) {
        out[i] = src[len - 1 - i];
    }
}

size_t conv_u64_to_hex(uint64_t value, char *out, size_t size) {
    char tmp[16];

    if (out == NULL || size == 0) {
        return 0;
    }

    size_t digits = conv_digits_reverse(value, CONV_HEX_BASE, tmp);
    if (size < digits + 3) { // "0x" + цифры + '\0'
        out[0] = '\0';
        return 0;
    }

    out[0] = '0';
    out[1] = 'x';
    conv_reverse_copy(tmp, digits, out + 2);
    out[digits + 2] = '\0';

    return digits + 2;
}

size_t conv_u64_to_dec(uint64_t value, char *out, size_t size) {
    char tmp[20];

    if (out == NULL || size == 0) {
        return 0;
    }

    size_t digits = conv_digits_reverse(value, CONV_DEC_BASE, tmp);
    if (size < digits + 1) { // цифры + '\0'
        out[0] = '\0';
        return 0;
    }

    conv_reverse_copy(tmp, digits, out);
    out[digits] = '\0';

    return digits;
}

size_t conv_i64_to_dec(int64_t value, char *out, size_t size) {
    char tmp[20];

    if (out == NULL || size == 0) {
        return 0;
    }

    // Модуль считаем в беззнаковой арифметике: для INT64_MIN она даёт
    // корректные 2^63, чего нельзя сделать обычным -value в int64_t.
    uint64_t magnitude = (value < 0) ? (uint64_t)0 - (uint64_t)value : (uint64_t)value;

    size_t digits = conv_digits_reverse(magnitude, CONV_DEC_BASE, tmp);
    size_t sign_len = (value < 0) ? 1 : 0;
    if (size < digits + sign_len + 1) { // знак + цифры + '\0'
        out[0] = '\0';
        return 0;
    }

    size_t pos = 0;
    if (value < 0) {
        out[pos++] = '-';
    }
    conv_reverse_copy(tmp, digits, out + pos);
    pos += digits;
    out[pos] = '\0';

    return pos;
}
