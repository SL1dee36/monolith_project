#ifndef MONOLITH_ARCH_IO_H
#define MONOLITH_ARCH_IO_H

static inline void outb(uint8_t val, uint16_t port)
{
    __asm__ volatile ("outb %0, %1" : : "a"(val), "Nd"(port));
}

static inline uint8_t inb(uint16_t port)
{
    uint8_t res;
    __asm__ volatile ("inb %1, %0" : "=a"(res) : "Nd"(port));
    return res;
}

#endif // MONOLITH_ARCH_IO_H