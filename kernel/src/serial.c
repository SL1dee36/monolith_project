#include "serial.h"
#include "io.h"

int serial_init(void) {
    outb(COM1_PORT + 1, 0x00);    // Disable all interrupts
    outb(COM1_PORT + 3, 0x80);    // Enable DLAB (set baud rate divisor)
    outb(COM1_PORT + 0, 0x01);    // Set divisor to 1 (lo byte) -> 115200 baud
    outb(COM1_PORT + 1, 0x00);    //                  (hi byte)
    outb(COM1_PORT + 3, 0x03);    // 8 bits, no parity, one stop bit (8N1)
    outb(COM1_PORT + 2, 0xC7);    // Enable FIFO, clear them, with 14-byte threshold
    outb(COM1_PORT + 4, 0x0B);    // IRQs enabled, RTS/DSR set

    // Optional loopback test
    outb(COM1_PORT + 4, 0x1E);    // Set in loopback mode
    outb(COM1_PORT + 0, 0xAE);    // Test byte
    if (inb(COM1_PORT + 0) != 0xAE) {
        return 1; // Failed loopback test
    }

    // Set normal operation mode (not loopback, with IRQs enabled)
    outb(COM1_PORT + 4, 0x0F);
    return 0;
}

static int serial_is_transmit_empty(void) {
    return inb(COM1_PORT + 5) & 0x20;
}

void serial_putchar(char c) {
    while (!serial_is_transmit_empty()) {
        // Wait until transmit buffer is ready
    }
    outb(COM1_PORT, c);
}

void serial_print(const char *str) {
    if (!str) return;
    while (*str) {
        if (*str == '\n') {
            serial_putchar('\r');
        }
        serial_putchar(*str);
        str++;
    }
}

void serial_print_hex(uint64_t val) {
    const char hex_chars[] = "0123456789ABCDEF";
    serial_print("0x");
    for (int i = 60; i >= 0; i -= 4) {
        uint8_t nibble = (val >> i) & 0xF;
        serial_putchar(hex_chars[nibble]);
    }
}

void serial_print_dec(uint64_t val) {
    if (val == 0) {
        serial_putchar('0');
        return;
    }
    char buf[32];
    int i = 0;
    while (val > 0) {
        buf[i++] = '0' + (val % 10);
        val /= 10;
    }
    for (int j = i - 1; j >= 0; j--) {
        serial_putchar(buf[j]);
    }
}
