#ifndef MONOLITH_LIB_KPRINTF_H
#define MONOLITH_LIB_KPRINTF_H

#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>

void console_put_char(char character_to_output);
void console_put_string(const char *null_terminated_string);

void console_print_signed(int64_t signed_value);
void console_print_unsigned(uint64_t unsigned_value);
void console_print_hexadecimal(uint64_t hexadecimal_value);
void console_print_pointer(const void *pointer_address);

void kprintf(const char *format_string, ...);

#endif /* MONOLITH_LIB_KPRINTF_H */
