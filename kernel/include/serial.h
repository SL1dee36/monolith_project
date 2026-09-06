#ifndef _DRIVERS_SERIAL_H
#define _DRIVERS_SERIAL_H 1

#include <stdint.h>

#define COM1_PORT 0x3F8

/**
 * Initialize UART COM1 serial port at 115200 baud, 8N1
 * Returns 0 on success, non-zero if hardware loopback check fails
 */
int serial_init(void);

/**
 * Write a single character to serial port
 */
void serial_putchar(char c);

/**
 * Write a null-terminated string to serial port
 */
void serial_print(const char *str);

/**
 * Write a 64-bit integer formatted as hexadecimal (e.g. 0x1234ABCD)
 */
void serial_print_hex(uint64_t val);

/**
 * Write a 64-bit integer formatted as decimal
 */
void serial_print_dec(uint64_t val);

#endif
