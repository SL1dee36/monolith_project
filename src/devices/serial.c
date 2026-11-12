#include "devices/serial.h"

#include "arch/io.h"

#define TIMEOUT 2000000
#define SERIAL_PORT_COUNT 4

static uint8_t serial_port_open[SERIAL_PORT_COUNT];
static volatile uint8_t serial_abort_write_flag[SERIAL_PORT_COUNT];

static int serial_port_index(uint16_t port)
{
    switch (port)
    {
        case COM1: return 0;
        case COM2: return 1;
        case COM3: return 2;
        case COM4: return 3;
        default:   return -1;
    }
}

static int serial_config_is_valid(const serial_config_t* config)
{
    if (config->baud_rate == 0) return 0;

    static const uint32_t valid_bauds[] = {
        110, 300, 600, 1200, 2400, 4800, 9600,
        14400, 19200, 38400, 57600, 115200,
        230400, 460800, 921600
    };
    size_t count = sizeof(valid_bauds) / sizeof(valid_bauds[0]);
    
    int baud_valid = 0;
    for (size_t i = 0; i < count; i++) {
        if (valid_bauds[i] == config->baud_rate) {
            baud_valid = 1;
            break;
        }
    }
    if (!baud_valid) return 0;

    if ((uint32_t)config->data_bits > (uint32_t)SERIAL_DATA_8B) return 0;

    if ((uint32_t)config->stop_bits > (uint32_t)SERIAL_STOP_2B) return 0;

    if (config->stop_bits == SERIAL_STOP_1_5B && config->data_bits != SERIAL_DATA_5B) return 0;
    if (config->stop_bits == SERIAL_STOP_2B && config->data_bits == SERIAL_DATA_5B) return 0;

    switch (config->parity)
    {
        case SERIAL_PARITY_NONE:
        case SERIAL_PARITY_ODD:
        case SERIAL_PARITY_EVEN:
        case SERIAL_PARITY_MARK:
        case SERIAL_PARITY_SPACE:
            break;
        default:
            return 0;
    }

    return 1;
}

serial_status_t serial_init(uint16_t port, serial_config_t config)
{
    int index = serial_port_index(port);
    if (index < 0)
        return SIO_BADPORT;

    if (serial_port_open[index])
        return SIO_OPENFAIL;

    if (!serial_config_is_valid(&config))
        return SIO_BADPARM;

    outb(0x00, port + 1);  // запретили прерывания

    outb(0x80, port + 3);  // Вкл DLAB

    uint32_t divisor = 115200 / config.baud_rate;  // делитель
    outb((uint8_t)(divisor & 0xFF), port + 0);         // запись младшего байта делителя тактового сигнала
    outb((uint8_t)((divisor >> 8) & 0xFF), port + 1);  // запись старшего байта делителя тактового сигнала

    uint8_t stop_bits = 0;
    switch(config.stop_bits)
    {
        case SERIAL_STOP_1B:
        stop_bits = 0x00;
        break;
        case SERIAL_STOP_1_5B:
        stop_bits = 0x04;
        break;
        case SERIAL_STOP_2B:
        stop_bits = 0x04;
        break;
        default:
        return SIO_BADPARM;
    }

    uint8_t lcr = (uint8_t)(config.data_bits | stop_bits | config.parity);
    outb(lcr, port + 3);   // выкл DLAB, биты данных, стоповые, чётности

    outb(0xC7, port + 2);  // вкл FIFO на 14 байт

    outb(0x0B, port + 4); // RTS, DTR, OUT2 в актив состояние

    serial_port_open[index] = 1;
    serial_abort_write_flag[index] = 0;

    return SIO_OK;
}

serial_status_t serial_close(uint16_t port)
{
    int index = serial_port_index(port);
    if (index < 0)
        return SIO_BADPORT;

    if (!serial_port_open[index])
        return SIO_NOTOPEN;

    serial_port_open[index] = 0;
    serial_abort_write_flag[index] = 1;

    uint32_t timeout = TIMEOUT;
    while (((inb(port + 5) & 0x40) == 0) && --timeout) {}

    outb(0x00, port + 1); // запретили прерывания

    outb(0x06, port + 2); // сброс приёмного и передающего FIFO

    outb(0x00, port + 4); // RTS и DTR в не актив состояние

    serial_abort_write_flag[index] = 0;

    return SIO_OK;
}

serial_status_t serial_putc(uint16_t port, char c)
{
    int index = serial_port_index(port);
    if (index < 0)
        return SIO_BADPORT;

    if (!serial_port_open[index])
        return SIO_NOTOPEN;

    if (serial_abort_write_flag[index])
    {
        serial_abort_write_flag[index] = 0;
        return SIO_ABORT_WRITE;
    }

    uint32_t timeout = TIMEOUT;
    while (((inb(port + 5) & 0x20) == 0) && --timeout) // ожидание появления свободного места в FIFO
    {
        if (serial_abort_write_flag[index])
        {
            serial_abort_write_flag[index] = 0;
            return SIO_ABORT_WRITE;
        }
    }

    if (timeout == 0)
        return SIO_WRITETIMEOUT;

    outb((uint8_t)c, port + 0);

    return SIO_OK;
}

serial_status_t serial_puts(uint16_t port, const char* str)
{
    if (str == 0)
        return SIO_BADPARM;

    int index = serial_port_index(port);
    if (index < 0)
        return SIO_BADPORT;

    if (!serial_port_open[index])
        return SIO_NOTOPEN;

    while (*str != '\0')
    {
        serial_status_t status;

        if (*str == '\n')
        {
            status = serial_putc(port, '\r');
            if (status != SIO_OK) return status;
        }

        status = serial_putc(port, *str++);
        if (status != SIO_OK) return status;
    }

    return SIO_OK;
}

serial_status_t serial_write(uint16_t port, const void* buffer, size_t len)
{
    if (buffer == NULL)
        return SIO_BADPARM;

    int index = serial_port_index(port);
    if (index < 0)
        return SIO_BADPORT;

    if (!serial_port_open[index])
        return SIO_NOTOPEN;

    const uint8_t* bytes = (const uint8_t*)buffer;
    
    for (size_t i = 0; i < len; ++i)
    {
        serial_status_t status;

        if (bytes[i] == (uint8_t)'\n')
        {
            status = serial_putc(port, '\r');
            if (status != SIO_OK) return status;
        }

        status = serial_putc(port, (char)bytes[i]);
        if (status != SIO_OK) return status;
    }

    return SIO_OK;
}

serial_status_t serial_getc(uint16_t port, char* c)
{
    if (c == 0)
        return SIO_BADPARM;

    int index = serial_port_index(port);
    if (index < 0)
        return SIO_BADPORT;

    if (!serial_port_open[index])
        return SIO_NOTOPEN;

    if ((inb(port + 5) & 0x01) == 0)
        return SIO_NODATA;

    *c = (char)inb(port + 0);

    return SIO_OK;
}

serial_status_t serial_abort_write(uint16_t port)
{
    int index = serial_port_index(port);
    if (index < 0)
        return SIO_BADPORT;

    if (!serial_port_open[index])
        return SIO_NOTOPEN;

    serial_abort_write_flag[serial_port_index(port)] = 1;
    return SIO_OK;
}