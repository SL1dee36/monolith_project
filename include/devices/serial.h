/**
 * @file serial.h
 * @brief Интерфейс драйвера последовательных портов COM1–COM4 (контроллер 16550 UART).
 *
 * @details
 * Зачем нужен этот файл:
 *   На ранних этапах загрузки ядра графический экран (Framebuffer) ещё не настроен,
 *   а при падении ядра экран может быть недоступен. Самый простой и надёжный способ
 *   вывода отладочных логов в ОС — последовательный порт (**UART** / COM-порт). В эмуляторе
 *   QEMU флаг `-serial stdio` перенаправляет всё, что ядро пишет в порт `COM1` (`0x3F8`),
 *   прямо в консоль разработчика.
 *
 * Как это работает:
 *   - Контроллер **16550 UART** программируется через 8 последовательных портов ввода-вывода
 *     начиная с базового адреса (`COM1 = 0x3F8`, `COM2 = 0x2F8`, `COM3 = 0x3E8`, `COM4 = 0x2E8`).
 *   - Перед работой вызывается `serial_init(port, config)`, где задаются скорость передачи
 *     (`baud_rate`, например 115200 бод), длина слова данных (5..8 бит), число стоп-бит
 *     и бит чётности (`parity`).
 *   - Далее функции `serial_putc`, `serial_puts`, `serial_write` и `serial_getc` позволяют
 *     отправлять и принимать байты с защитой от зависания по таймауту.
 *
 * Словарь терминов для разработчика:
 *   - **UART (Universal Asynchronous Receiver-Transmitter)**: микросхема последовательного
 *     интерфейса (RS-232 / COM-порт), передающая байты по одному биту за такт.
 *   - **Baud Rate (Бодрейт)**: скорость передачи данных в битах в секунду (например, `115200`).
 *   - **Parity (Чётность) и Stop Bits (Стоп-биты)**: служебные биты кадра UART для
 *     обнаружения ошибок передачи и разделения байтов; стандарт для отладки — `8N1`
 *     (8 бит данных, без чётности, 1 стоп-бит).
 */

#ifndef MONOLITH_DEVICES_SERIAL_H
#define MONOLITH_DEVICES_SERIAL_H

#include <stdint.h>
#include <stddef.h>

#define COM1 0x3F8
#define COM2 0x2F8
#define COM3 0x3E8
#define COM4 0x2E8

typedef enum {
    SIO_OK = 0,
    SIO_BADPORT = -1,
    SIO_NODATA = -4,
    SIO_OPENFAIL = -5,
    SIO_BADPARM = -6,
    SIO_ABORT_WRITE = -7,
    SIO_WRITETIMEOUT = -8,
    SIO_NOTOPEN = -9
} serial_status_t;

typedef enum {
    SERIAL_DATA_5B = 0x00,
    SERIAL_DATA_6B = 0x01,
    SERIAL_DATA_7B = 0x02,
    SERIAL_DATA_8B = 0x03
} serial_data_t;

typedef enum { SERIAL_STOP_1B, SERIAL_STOP_1_5B, SERIAL_STOP_2B } serial_stop_t;

typedef enum {
    SERIAL_PARITY_NONE = 0x00,
    SERIAL_PARITY_ODD = 0x08,
    SERIAL_PARITY_EVEN = 0x18,
    SERIAL_PARITY_MARK = 0x28,
    SERIAL_PARITY_SPACE = 0x38
} serial_parity_t;

typedef struct {
    uint32_t baud_rate;
    serial_data_t data_bits;
    serial_stop_t stop_bits;
    serial_parity_t parity;
} serial_config_t;

serial_status_t serial_init(uint16_t port, serial_config_t config);

serial_status_t serial_close(uint16_t port);

serial_status_t serial_putc(uint16_t port, char c);

serial_status_t serial_puts(uint16_t port, const char *str);

serial_status_t serial_write(uint16_t port, const void *buffer, size_t len);

serial_status_t serial_getc(uint16_t port, char *c);

serial_status_t serial_abort_write(uint16_t port);

#endif // MONOLITH_DEVICES_SERIAL_H