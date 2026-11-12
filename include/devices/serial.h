#ifndef MONOLITH_DEVICES_SERIAL_H
#define MONOLITH_DEVICES_SERIAL_H

#include <stdint.h>

#define COM1 0x3F8
#define COM2 0x2F8
#define COM3 0x3E8
#define COM4 0x2E8

typedef enum {
    SIO_OK           = 1,
    SIO_BADPORT      = -1,
    SIO_NODATA       = -4,
    SIO_OPENFAIL     = -5,
    SIO_RTS_BY_HW    = -6,
    SIO_BADPARM      = -7,
    SIO_ABORT_WRITE  = -11,
    SIO_WRITETIMEOUT = -12,
    SIO_NOTOPEN      = -13
} serial_status_t;

typedef enum {
    SERIAL_DATA_5B = 0x00,
    SERIAL_DATA_6B = 0x01,
    SERIAL_DATA_7B = 0x02,
    SERIAL_DATA_8B = 0x03
} serial_data_t;

typedef enum {
    SERIAL_STOP_1B,
    SERIAL_STOP_1_5B,
    SERIAL_STOP_2B
} serial_stop_t;

typedef enum {
    SERIAL_PARITY_NONE  = 0x00,
    SERIAL_PARITY_ODD   = 0x08,
    SERIAL_PARITY_EVEN  = 0x18,
    SERIAL_PARITY_MARK  = 0x28,
    SERIAL_PARITY_SPACE = 0x38
} serial_parity_t;

typedef struct {
    uint32_t baud_rate;
    serial_data_t data_bits;
    serial_stop_t stop_bits;
    serial_parity_t parity;
} serial_config_t;

serial_status_t serial_init(uint16_t base_port, serial_config_t config);

serial_status_t serial_close(uint16_t port);

serial_status_t serial_putc(uint16_t port, char c);

serial_status_t serial_puts(uint16_t port, const char* str);

serial_status_t serial_write(uint16_t port, const char* buffer, uint32_t len);

serial_status_t serial_getc(uint16_t port, char* c);

serial_status_t serial_abort_write(uint16_t port);

#endif // MONOLITH_DEVICES_SERIAL_H