#ifndef MONOLITH_DRIVERS_SERIAL_H
#define MONOLITH_DRIVERS_SERIAL_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#define SERIAL_COM1_BASE_PORT 0x03F8
#define SERIAL_COM2_BASE_PORT 0x02F8

#define SERIAL_INITIALIZATION_SUCCESS 0
#define SERIAL_INITIALIZATION_FAULT   1

int serial_port_initialize(uint16_t port_base);
bool serial_is_transmit_buffer_empty(uint16_t port_base);
bool serial_has_received_byte(uint16_t port_base);

void serial_write_byte(uint16_t port_base, uint8_t byte_data);
uint8_t serial_read_byte(uint16_t port_base);

void serial_write_string(uint16_t port_base, const char *null_terminated_string);

#endif /* MONOLITH_DRIVERS_SERIAL_H */
