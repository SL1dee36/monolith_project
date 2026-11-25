#include "devices/serial.h"

#include "arch/io.h"

#define TIMEOUT 2000000
#define SERIAL_PORT_COUNT 4
#define SERIAL_BASE_BAUD 115200u

/*
 * Рефакторинг (Replace Array with Object):
 * вместо двух параллельных массивов serial_port_open[] и serial_abort_write_flag[]
 * состояние каждого COM-порта инкапсулировано в единой структуре.
 */
typedef struct {
    uint16_t base_port;
    uint8_t is_open;
    volatile uint8_t abort_write;
} serial_port_state_t;

static serial_port_state_t serial_ports[SERIAL_PORT_COUNT] = {
    { .base_port = COM1, .is_open = 0, .abort_write = 0 },
    { .base_port = COM2, .is_open = 0, .abort_write = 0 },
    { .base_port = COM3, .is_open = 0, .abort_write = 0 },
    { .base_port = COM4, .is_open = 0, .abort_write = 0 }
};

static serial_port_state_t* serial_get_port(uint16_t port)
{
    for (size_t i = 0; i < SERIAL_PORT_COUNT; ++i)
    {
        if (serial_ports[i].base_port == port)
            return &serial_ports[i];
    }
    return NULL;
}

/*
 * Рефакторинг (Replace Type Code with State/Strategy):
 * логика проверки совместимости и битового кодирования стоп-битов
 * вынесена в таблицу стратегий вместо дублирующихся switch/if по serial_stop_t.
 */
typedef struct {
    uint8_t lcr_bit;
    int (*is_compatible)(serial_data_t data_bits);
} serial_stop_strategy_t;

static int stop_1b_compatible(serial_data_t data_bits)
{
    (void)data_bits;
    return 1;
}

static int stop_1_5b_compatible(serial_data_t data_bits)
{
    return data_bits == SERIAL_DATA_5B;
}

static int stop_2b_compatible(serial_data_t data_bits)
{
    return data_bits != SERIAL_DATA_5B;
}

static const serial_stop_strategy_t* serial_get_stop_strategy(serial_stop_t stop_bits)
{
    static const serial_stop_strategy_t strategies[] = {
        [SERIAL_STOP_1B]   = { .lcr_bit = 0x00, .is_compatible = stop_1b_compatible },
        [SERIAL_STOP_1_5B] = { .lcr_bit = 0x04, .is_compatible = stop_1_5b_compatible },
        [SERIAL_STOP_2B]   = { .lcr_bit = 0x04, .is_compatible = stop_2b_compatible }
    };

    if ((uint32_t)stop_bits > (uint32_t)SERIAL_STOP_2B)
        return NULL;

    return &strategies[stop_bits];
}

/*
 * Рефакторинг (Replace Temp with Query):
 * замена временной переменной baud_valid вызовом функции-запроса.
 */
static int serial_baud_is_valid(uint32_t baud_rate)
{
    if (baud_rate == 0)
        return 0;

    static const uint32_t valid_bauds[] = {
        110, 300, 600, 1200, 2400, 4800, 9600,
        14400, 19200, 38400, 57600, 115200,
        230400, 460800, 921600
    };
    size_t count = sizeof(valid_bauds) / sizeof(valid_bauds[0]);

    for (size_t i = 0; i < count; ++i)
    {
        if (valid_bauds[i] == baud_rate)
            return 1;
    }
    return 0;
}

/*
 * Рефакторинг (Replace Temp with Query):
 * замена временной переменной divisor вызовом функции-запроса с защитой от 0.
 */
static uint16_t serial_calc_divisor(uint32_t baud_rate)
{
    if (baud_rate == 0 || baud_rate >= SERIAL_BASE_BAUD)
        return 1;

    return (uint16_t)(SERIAL_BASE_BAUD / baud_rate);
}

/*
 * Рефакторинг (Replace Temp with Query):
 * замена временных переменных stop_bits и lcr вызовом функции-запроса.
 */
static uint8_t serial_build_lcr(const serial_config_t* config,
                                const serial_stop_strategy_t* stop_strategy)
{
    return (uint8_t)(config->data_bits | stop_strategy->lcr_bit | config->parity);
}

static int serial_config_is_valid(const serial_config_t* config)
{
    if (config == NULL)
        return 0;

    if (!serial_baud_is_valid(config->baud_rate))
        return 0;

    if ((uint32_t)config->data_bits > (uint32_t)SERIAL_DATA_8B)
        return 0;

    const serial_stop_strategy_t* stop_strategy = serial_get_stop_strategy(config->stop_bits);
    if (stop_strategy == NULL || !stop_strategy->is_compatible(config->data_bits))
        return 0;

    switch (config->parity)
    {
        case SERIAL_PARITY_NONE:
        case SERIAL_PARITY_ODD:
        case SERIAL_PARITY_EVEN:
        case SERIAL_PARITY_MARK:
        case SERIAL_PARITY_SPACE:
            return 1;
        default:
            return 0;
    }
}

serial_status_t serial_init(uint16_t port, serial_config_t config)
{
    serial_port_state_t* dev = serial_get_port(port);
    if (dev == NULL)
        return SIO_BADPORT;

    if (dev->is_open)
        return SIO_OPENFAIL;

    if (!serial_config_is_valid(&config))
        return SIO_BADPARM;

    const serial_stop_strategy_t* stop_strategy = serial_get_stop_strategy(config.stop_bits);
    if (stop_strategy == NULL)
        return SIO_BADPARM;

    outb(0x00, port + 1);  // запретили прерывания
    outb(0x80, port + 3);  // вкл DLAB

    outb((uint8_t)(serial_calc_divisor(config.baud_rate) & 0xFF), port + 0);        // младший байт делителя
    outb((uint8_t)((serial_calc_divisor(config.baud_rate) >> 8) & 0xFF), port + 1); // старший байт делителя

    outb(serial_build_lcr(&config, stop_strategy), port + 3); // выкл DLAB, биты данных, стоповые, чётности
    outb(0xC7, port + 2);  // вкл FIFO на 14 байт
    outb(0x0B, port + 4);  // RTS, DTR, OUT2 в активное состояние

    dev->is_open = 1;
    dev->abort_write = 0;

    return SIO_OK;
}

serial_status_t serial_close(uint16_t port)
{
    serial_port_state_t* dev = serial_get_port(port);
    if (dev == NULL)
        return SIO_BADPORT;

    if (!dev->is_open)
        return SIO_NOTOPEN;

    dev->is_open = 0;
    dev->abort_write = 1;

    uint32_t timeout = TIMEOUT;
    while (((inb(port + 5) & 0x40) == 0) && --timeout) {}

    outb(0x00, port + 1); // запретили прерывания
    outb(0x06, port + 2); // сброс приёмного и передающего FIFO
    outb(0x00, port + 4); // RTS и DTR в неактивное состояние

    dev->abort_write = 0;

    return SIO_OK;
}

serial_status_t serial_putc(uint16_t port, char c)
{
    serial_port_state_t* dev = serial_get_port(port);
    if (dev == NULL)
        return SIO_BADPORT;

    if (!dev->is_open)
        return SIO_NOTOPEN;

    if (dev->abort_write)
    {
        dev->abort_write = 0;
        return SIO_ABORT_WRITE;
    }

    uint32_t timeout = TIMEOUT;
    while (((inb(port + 5) & 0x20) == 0) && --timeout) // ожидание появления свободного места в FIFO
    {
        if (dev->abort_write)
        {
            dev->abort_write = 0;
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
    if (str == NULL)
        return SIO_BADPARM;

    serial_port_state_t* dev = serial_get_port(port);
    if (dev == NULL)
        return SIO_BADPORT;

    if (!dev->is_open)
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

    serial_port_state_t* dev = serial_get_port(port);
    if (dev == NULL)
        return SIO_BADPORT;

    if (!dev->is_open)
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
    if (c == NULL)
        return SIO_BADPARM;

    serial_port_state_t* dev = serial_get_port(port);
    if (dev == NULL)
        return SIO_BADPORT;

    if (!dev->is_open)
        return SIO_NOTOPEN;

    if ((inb(port + 5) & 0x01) == 0)
        return SIO_NODATA;

    *c = (char)inb(port + 0);

    return SIO_OK;
}

serial_status_t serial_abort_write(uint16_t port)
{
    serial_port_state_t* dev = serial_get_port(port);
    if (dev == NULL)
        return SIO_BADPORT;

    if (!dev->is_open)
        return SIO_NOTOPEN;

    dev->abort_write = 1;
    return SIO_OK;
}
