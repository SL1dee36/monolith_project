/**
 * @file io.h (mock для host-тестов)
 * @brief Заглушка (mock) интерфейса портов ввода-вывода x86 для модульных тестов на хосте.
 *
 * @details
 * Зачем нужен этот файл:
 *   Юнит-тесты ядра (`tests/*.cpp`) собираются и запускаются как обычные пользовательские
 *   программы под ОС разработчика (Ring 3), где выполнение инструкций `inb`/`outb`
 *   запрещено процессором и мгновенно вызывает ошибку защиты (`#GP` / Segmentation Fault).
 *   При сборке тестов вместо настоящего `include/arch/io.h` подключается этот файл:
 *   `inb`/`outb` и др. объявлены как обычные C-функции (с `extern "C"` для C++ тестов),
 *   а их поведение имитируется в коде тестов (записью/чтением фейковых регистров).
 *
 * Словарь терминов для разработчика:
 *   - **Mock (Мок / Заглушка)**: подменная реализация низкоуровневого модуля,
 *     позволяющая тестировать логику драйверов (PIC, UART, клавиатура) без запуска
 *     эмулятора QEMU или реального железа.
 *   - **Host-тесты**: тесты, запускаемые на машине разработчика (host), а не внутри
 *     целевой ОС (target).
 */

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
