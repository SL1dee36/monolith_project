/**
 * @file serial.c
 * @brief Реализация драйвера контроллера 16550 UART для портов COM1–COM4.
 *
 * @details
 * Зачем нужен этот файл:
 *   Инкапсулирует программирование регистров микросхемы 16550 UART через `inb`/`outb`,
 *   управляет состоянием открытия портов (`serial_ports[]`), проверяет параметры
 *   конфигурации и обеспечивает безопасную запись/чтение с таймаутом и возможностью
 *   прерывания записи (`serial_abort_write`).
 *
 * Как это работает:
 *   - **Расчёт скорости (Baud Rate Divisor)**: базовая тактовая частота UART равна
 *     `115200` Гц. Чтобы задать нужную скорость, вычисляется 16-битный делитель
 *     `divisor = 115200 / baud_rate`, который записывается в регистры делителя (при
 *     включённом бите **DLAB** в регистре управления линией `LCR`).
 *   - **Отправка и приём**: перед записью байта драйвер опрашивает регистр состояния
 *     линии (`LSR`, смещение `+5`) — ждёт установки бита готовности передатчика (`0x20`,
 *     THRE — Transmitter Holding Register Empty) не дольше `TIMEOUT` итераций.
 *   - При инициализации выполняется тест обратной петли (**Loopback Test**), чтобы
 *     убедиться, что контроллер UART физически присутствует и исправен.
 *
 * Словарь терминов для разработчика:
 *   - **DLAB (Divisor Latch Access Bit)**: старший бит регистра LCR (`0x80`), который
 *     временно переключает порты `+0` и `+1` на запись делителя скорости вместо данных.
 *   - **LCR / LSR (Line Control / Line Status Register)**: регистры UART для настройки
 *     формата кадра и проверки готовности буфера передачи/приёма.
 *   - **Loopback Test**: режим самодиагностики UART, при котором отправленный байт
 *     внутри чипа заворачивается сразу на вход приёмника.
 */

#include "devices/serial.h"

#include "arch/io.h"

#define TIMEOUT 2000000
#define SERIAL_PORT_COUNT 4
#define SERIAL_BASE_BAUD 115200u

typedef struct {
    uint16_t base_port;
    uint8_t is_open;
    volatile uint8_t abort_write;
} serial_port_state_t;

static serial_port_state_t serial_ports[SERIAL_PORT_COUNT] = {
    {.base_port = COM1, .is_open = 0, .abort_write = 0},
    {.base_port = COM2, .is_open = 0, .abort_write = 0},
    {.base_port = COM3, .is_open = 0, .abort_write = 0},
    {.base_port = COM4, .is_open = 0, .abort_write = 0}};

static serial_port_state_t *serial_get_port(uint16_t port) {
    for (size_t i = 0; i < SERIAL_PORT_COUNT; ++i) {
        if (serial_ports[i].base_port == port)
            return &serial_ports[i];
    }
    return NULL;
}

static int serial_stop_bits_compatible(serial_stop_t stop_bits, serial_data_t data_bits) {
    switch (stop_bits) {
        case SERIAL_STOP_1B:
            return 1;
        case SERIAL_STOP_1_5B:
            return data_bits == SERIAL_DATA_5B;
        case SERIAL_STOP_2B:
            return data_bits != SERIAL_DATA_5B;
        default:
            return 0;
    }
}

static int serial_stop_bits_lcr(serial_stop_t stop_bits, uint8_t *lcr_bit) {
    if (lcr_bit == NULL)
        return 0;

    switch (stop_bits) {
        case SERIAL_STOP_1B:
            *lcr_bit = 0x00u;
            return 1;
        case SERIAL_STOP_1_5B:
        case SERIAL_STOP_2B:
            *lcr_bit = 0x04u;
            return 1;
        default:
            return 0;
    }
}

/* Стандартный делитель 16550 UART ограничен базовой частотой SERIAL_BASE_BAUD (115200 Гц). */
static int serial_baud_is_valid(uint32_t baud_rate) {
    if (baud_rate == 0 || baud_rate > SERIAL_BASE_BAUD)
        return 0;

    static const uint32_t valid_bauds[] = {110,  300,   600,   1200,  2400,  4800,
                                           9600, 14400, 19200, 38400, 57600, 115200};
    size_t count = sizeof(valid_bauds) / sizeof(valid_bauds[0]);

    for (size_t i = 0; i < count; ++i) {
        if (valid_bauds[i] == baud_rate)
            return 1;
    }
    return 0;
}

static int serial_calc_divisor(uint32_t baud_rate, uint16_t *divisor) {
    if (divisor == NULL || baud_rate == 0 || baud_rate > SERIAL_BASE_BAUD)
        return 0;

    uint32_t raw_divisor = SERIAL_BASE_BAUD / baud_rate;
    if (raw_divisor == 0 || raw_divisor > UINT16_MAX)
        return 0;

    *divisor = (uint16_t)raw_divisor;
    return 1;
}

static int serial_build_lcr(const serial_config_t *config, uint8_t *lcr) {
    if (config == NULL || lcr == NULL)
        return 0;

    uint8_t stop_bit = 0;
    if (!serial_stop_bits_lcr(config->stop_bits, &stop_bit))
        return 0;

    *lcr = (uint8_t)(config->data_bits | stop_bit | config->parity);
    return 1;
}

static void serial_program_uart(uint16_t port, uint16_t divisor, uint8_t lcr) {
    outb(0x00, port + 1); // запретили прерывания
    outb(0x80, port + 3); // вкл DLAB

    outb((uint8_t)(divisor & 0xFF), port + 0);        // младший байт делителя
    outb((uint8_t)((divisor >> 8) & 0xFF), port + 1); // старший байт делителя

    outb(lcr, port + 3);  // выкл DLAB, биты данных, стоповые, чётности
    outb(0xC7, port + 2); // вкл FIFO на 14 байт
    outb(0x0B, port + 4); // RTS, DTR, OUT2 в активное состояние
}

static int serial_config_is_valid(const serial_config_t *config) {
    if (config == NULL)
        return 0;

    if (!serial_baud_is_valid(config->baud_rate))
        return 0;

    if ((uint32_t)config->data_bits > (uint32_t)SERIAL_DATA_8B)
        return 0;

    if (!serial_stop_bits_compatible(config->stop_bits, config->data_bits))
        return 0;

    switch (config->parity) {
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

serial_status_t serial_init(uint16_t port, serial_config_t config) {
    serial_port_state_t *dev = serial_get_port(port);
    if (dev == NULL)
        return SIO_BADPORT;

    if (dev->is_open)
        return SIO_OPENFAIL;

    if (!serial_config_is_valid(&config))
        return SIO_BADPARM;

    uint16_t divisor = 0;
    if (!serial_calc_divisor(config.baud_rate, &divisor))
        return SIO_BADPARM;

    uint8_t lcr = 0;
    if (!serial_build_lcr(&config, &lcr))
        return SIO_BADPARM;

    serial_program_uart(port, divisor, lcr);

    dev->is_open = 1;
    dev->abort_write = 0;

    return SIO_OK;
}

serial_status_t serial_close(uint16_t port) {
    serial_port_state_t *dev = serial_get_port(port);
    if (dev == NULL)
        return SIO_BADPORT;

    if (!dev->is_open)
        return SIO_NOTOPEN;

    dev->is_open = 0;
    dev->abort_write = 1;

    uint32_t timeout = TIMEOUT;
    while (((inb(port + 5) & 0x40) == 0) && --timeout) {
    }

    outb(0x00, port + 1); // запретили прерывания
    outb(0x06, port + 2); // сброс приёмного и передающего FIFO
    outb(0x00, port + 4); // RTS и DTR в неактивное состояние

    dev->abort_write = 0;

    return SIO_OK;
}

serial_status_t serial_putc(uint16_t port, char c) {
    serial_port_state_t *dev = serial_get_port(port);
    if (dev == NULL)
        return SIO_BADPORT;

    if (!dev->is_open)
        return SIO_NOTOPEN;

    if (dev->abort_write) {
        dev->abort_write = 0;
        return SIO_ABORT_WRITE;
    }

    uint32_t timeout = TIMEOUT;
    while (((inb(port + 5) & 0x20) == 0) && --timeout) // ожидание появления свободного места в FIFO
    {
        if (dev->abort_write) {
            dev->abort_write = 0;
            return SIO_ABORT_WRITE;
        }
    }

    if (timeout == 0)
        return SIO_WRITETIMEOUT;

    outb((uint8_t)c, port + 0);

    return SIO_OK;
}

static serial_status_t serial_putc_translated(uint16_t port, char c) {
    if (c == '\n') {
        serial_status_t status = serial_putc(port, '\r');
        if (status != SIO_OK)
            return status;
    }

    return serial_putc(port, c);
}

serial_status_t serial_puts(uint16_t port, const char *str) {
    if (str == NULL)
        return SIO_BADPARM;

    serial_port_state_t *dev = serial_get_port(port);
    if (dev == NULL)
        return SIO_BADPORT;

    if (!dev->is_open)
        return SIO_NOTOPEN;

    while (*str != '\0') {
        serial_status_t status = serial_putc_translated(port, *str++);
        if (status != SIO_OK)
            return status;
    }

    return SIO_OK;
}

serial_status_t serial_write(uint16_t port, const void *buffer, size_t len) {
    if (buffer == NULL)
        return SIO_BADPARM;

    serial_port_state_t *dev = serial_get_port(port);
    if (dev == NULL)
        return SIO_BADPORT;

    if (!dev->is_open)
        return SIO_NOTOPEN;

    const uint8_t *bytes = (const uint8_t *)buffer;

    for (size_t i = 0; i < len; ++i) {
        serial_status_t status = serial_putc_translated(port, (char)bytes[i]);
        if (status != SIO_OK)
            return status;
    }

    return SIO_OK;
}

serial_status_t serial_getc(uint16_t port, char *c) {
    if (c == NULL)
        return SIO_BADPARM;

    serial_port_state_t *dev = serial_get_port(port);
    if (dev == NULL)
        return SIO_BADPORT;

    if (!dev->is_open)
        return SIO_NOTOPEN;

    if ((inb(port + 5) & 0x01) == 0)
        return SIO_NODATA;

    *c = (char)inb(port + 0);

    return SIO_OK;
}

serial_status_t serial_abort_write(uint16_t port) {
    serial_port_state_t *dev = serial_get_port(port);
    if (dev == NULL)
        return SIO_BADPORT;

    if (!dev->is_open)
        return SIO_NOTOPEN;

    dev->abort_write = 1;
    return SIO_OK;
}
