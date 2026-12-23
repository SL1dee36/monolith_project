#ifndef MONOLITH_ARCH_IO_H
#define MONOLITH_ARCH_IO_H

#include <stdint.h>

#define IO_WAIT_PORT 0x80

#ifdef __cplusplus
extern "C" {
#endif

/* Аппаратные операции заменяются реализациями host-тестов. */
void outb(uint8_t val, uint16_t port);
uint8_t inb(uint16_t port);
void outw(uint16_t val, uint16_t port);
uint16_t inw(uint16_t port);
void outl(uint32_t val, uint16_t port);
uint32_t inl(uint16_t port);

#ifdef __cplusplus
}
#endif

static inline void io_wait(void) {
    outb(0, IO_WAIT_PORT);
}

#endif
