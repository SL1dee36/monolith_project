#include "devices/serial.h"

#include "arch/io.h"

void serial_init(uint16_t base_port, serial_config_t config)
{
    outb(0x00, base_port + 1);  // запретили прерывания

    outb(0x80, base_port + 3);  // Вкл DLAB

    uint32_t divisor = 115200 / config.baud_rate;  // делитель
    outb((uint8_t)(divisor & 0xFF), base_port + 0);         // запись младшего байта делителя тактового сигнала
    outb((uint8_t)((divisor >> 8) & 0xFF), base_port + 1);  // запись старшего байта делителя тактового сигнала

    uint8_t stop_bits = 0;
    switch(config.stop_bits)
    {
        case SERIAL_STOP_1B:
        stop_bits = 0x00;
        break;
        case SERIAL_STOP_1_5B:
        if(config.data_bits != SERIAL_DATA_5B) {}
            // Выдавать ошибку
        stop_bits = 0x04;
        break;
        case SERIAL_STOP_2B:
        stop_bits = 0x04;
        break;
    }

    uint8_t lcr = config.data_bits | stop_bits | config.parity;
    outb(lcr, base_port + 3);   // выкл DLAB, биты данных, стоповые, чётности

    outb(0xC7, base_port + 2);  // вкл FIFO на 14 байт
}

void serial_putc(uint16_t port, char c)
{
    uint32_t timeout = 2000000;
    while (((inb(port + 5) & 0x20) == 0) && --timeout) {} // ожидание появления свободного места в FIFO
    if (timeout == 0) { return; }

    outb((uint8_t)c, port + 0);
}

void serial_puts(uint16_t port, const char* str)
{
    if(str == 0) return;
    while (*str != '\0') 
    {
        if (*str == '\n') 
            serial_putc(port, '\r');

        serial_putc(port, *str++);
    }
}

void serial_write(uint16_t port, const char* buffer, uint32_t len)
{
    if (buffer == 0) return;
    for (uint32_t i = 0; i < len; ++i) 
    {
        if (buffer[i] == '\n') 
            serial_putc(port, '\r');
        
        serial_putc(port, buffer[i]);
    }
}

void serial_getc(uint16_t port, char* c) 
{
    if (c == 0) return;
    *c = (char)inb(port + 0);
}