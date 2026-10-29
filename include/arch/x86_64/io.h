#ifndef MONOLITH_ARCH_X86_64_IO_H
#define MONOLITH_ARCH_X86_64_IO_H

#include <stdint.h>

static inline void port_byte_out(uint16_t port_number, uint8_t byte_data) {
    __asm__ volatile ("outb %0, %1" : : "a"(byte_data), "Nd"(port_number));
}

static inline uint8_t port_byte_in(uint16_t port_number) {
    uint8_t received_byte;
    __asm__ volatile ("inb %1, %0" : "=a"(received_byte) : "Nd"(port_number));
    return received_byte;
}

static inline void port_word_out(uint16_t port_number, uint16_t word_data) {
    __asm__ volatile ("outw %0, %1" : : "a"(word_data), "Nd"(port_number));
}

static inline uint16_t port_word_in(uint16_t port_number) {
    uint16_t received_word;
    __asm__ volatile ("inw %1, %0" : "=a"(received_word) : "Nd"(port_number));
    return received_word;
}

static inline void port_long_out(uint16_t port_number, uint32_t long_data) {
    __asm__ volatile ("outl %0, %1" : : "a"(long_data), "Nd"(port_number));
}

static inline uint32_t port_long_in(uint16_t port_number) {
    uint32_t received_long;
    __asm__ volatile ("inl %1, %0" : "=a"(received_long) : "Nd"(port_number));
    return received_long;
}

static inline void port_io_wait(void) {
    /* Порт 0x80 традиционно используется для POST-кодов материнской платы
     * и безопасен для внесения аппаратной задержки ~1-4 микросекунды на шине ISA. */
    port_byte_out(0x80, 0x00);
}

#endif /* MONOLITH_ARCH_X86_64_IO_H */
