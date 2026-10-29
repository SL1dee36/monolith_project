#include "drivers/serial.h"
#include "arch/x86_64/io.h"

static void serial_configure_line_and_baud(uint16_t port_base, uint16_t baud_divisor) {
    port_byte_out(port_base + 1, 0x00);
    port_byte_out(port_base + 3, 0x80);
    port_byte_out(port_base + 0, (uint8_t)(baud_divisor & 0xFF));
    port_byte_out(port_base + 1, (uint8_t)((baud_divisor >> 8) & 0xFF));
    /* 8 бит, без проверки четности, 1 стоп-бит */
    port_byte_out(port_base + 3, 0x03);
}

static int serial_test_loopback_mode(uint16_t port_base) {
    port_byte_out(port_base + 4, 0x1E);
    port_byte_out(port_base + 0, 0xAE);
    if (port_byte_in(port_base + 0) != 0xAE) {
        return SERIAL_INITIALIZATION_FAULT;
    }
    port_byte_out(port_base + 4, 0x0F);
    return SERIAL_INITIALIZATION_SUCCESS;
}

int serial_port_initialize(uint16_t port_base) {
    serial_configure_line_and_baud(port_base, 1);
    port_byte_out(port_base + 2, 0xC7);
    return serial_test_loopback_mode(port_base);
}

bool serial_is_transmit_buffer_empty(uint16_t port_base) {
    return (port_byte_in(port_base + 5) & 0x20) != 0;
}

bool serial_has_received_byte(uint16_t port_base) {
    return (port_byte_in(port_base + 5) & 0x01) != 0;
}

void serial_write_byte(uint16_t port_base, uint8_t byte_data) {
    while (!serial_is_transmit_buffer_empty(port_base)) {
    }
    if (byte_data == '\n') {
        port_byte_out(port_base, '\r');
        while (!serial_is_transmit_buffer_empty(port_base)) {
        }
    }
    port_byte_out(port_base, byte_data);
}

uint8_t serial_read_byte(uint16_t port_base) {
    while (!serial_has_received_byte(port_base)) {
    }
    return port_byte_in(port_base);
}

void serial_write_string(uint16_t port_base, const char *null_terminated_string) {
    if (null_terminated_string == NULL) {
        return;
    }
    for (size_t index = 0; null_terminated_string[index] != '\0'; index++) {
        serial_write_byte(port_base, (uint8_t)null_terminated_string[index]);
    }
}
