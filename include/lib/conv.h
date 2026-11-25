#ifndef MONOLITH_LIB_CONV_H
#define MONOLITH_LIB_CONV_H

#include <stdint.h>
#include <stddef.h>

// Гарантированный запас байт под строку с учётом терминирующего '\0':
// hex  -> "0x" + 16 цифр + '\0'
// dec  -> 20 цифр (максимум для uint64_t) + '\0'
// signed -> '-' + 19 цифр + '\0' (INT64_MIN даёт 19 цифр)
#define CONV_HEX_STR_MAX 19
#define CONV_DEC_STR_MAX 21

// Все функции возвращают длину полученной строки БЕЗ учёта '\0'.
// При ошибке (NULL-буфер, нехватка места) возвращают 0 и обнуляют out[0],
// поэтому 0 никогда не является длиной корректного результата.

// Формат: 0x0, 0xFF, 0xFFF32AA (без ведущих нулей, цифры заглавные)
size_t conv_u64_to_hex(uint64_t value, char *out, size_t size);

// Формат: 0, 10, 18446744073709551615
size_t conv_u64_to_dec(uint64_t value, char *out, size_t size);

// Формат: 0, -10, -9223372036854775808
size_t conv_i64_to_dec(int64_t value, char *out, size_t size);

#endif /* MONOLITH_LIB_CONV_H */
