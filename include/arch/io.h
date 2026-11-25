#ifndef MONOLITH_ARCH_IO_H
#define MONOLITH_ARCH_IO_H

#include <stdint.h>

/** @brief Порт 0x80, традиционно используемый для короткой задержки ввода-вывода. */
#define IO_WAIT_PORT 0x80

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

static inline void outw(uint16_t val, uint16_t port)
{
    __asm__ volatile ("outw %0, %1" : : "a"(val), "Nd"(port));
}

static inline uint16_t inw(uint16_t port)
{
    uint16_t res;
    __asm__ volatile ("inw %1, %0" : "=a"(res) : "Nd"(port));
    return res;
}

static inline void outl(uint32_t val, uint16_t port)
{
    __asm__ volatile ("outl %0, %1" : : "a"(val), "Nd"(port));
}

static inline uint32_t inl(uint16_t port)
{
    uint32_t res;
    __asm__ volatile ("inl %1, %0" : "=a"(res) : "Nd"(port));
    return res;
}

/**
 * @brief Короткая аппаратная задержка для медленных устройств ввода-вывода.
 *
 * Запись в неиспользуемый порт IO_WAIT_PORT занимает достаточно времени,
 * чтобы контроллер (например, 8259A PIC) успел обработать предыдущую
 * команду. Используется между командами инициализации PIC.
 */
static inline void io_wait(void)
{
    outb(0, IO_WAIT_PORT);
}

#endif // MONOLITH_ARCH_IO_H