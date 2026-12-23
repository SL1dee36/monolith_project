/**
 * @file test_serial.cpp
 * @brief Модульные host-тесты драйвера последовательного порта 16550 UART (`src/devices/serial.c`).
 *
 * @details
 * Зачем нужен этот файл:
 *   Проверяет инициализацию COM1–COM4, настройку скорости (Baud Rate) и формата кадра
 *   (data bits, stop bits, parity), передачу и приём байтов, таймаут при занятом
 *   передатчике и досрочную отмену записи (`serial_abort_write`).
 *
 * Как устроены моки (заглушки):
 *   - Структура `Uart` для каждого из 4 портов моделирует регистр статуса линии (`LSR`),
 *     приёмный буфер (`rx`) и сценарий ответов (`script`), перехватывая все `inb`/`outb`.
 */

#include <gtest/gtest.h>
#include <array>
#include <cstdint>
#include <deque>
#include <utility>
#include <vector>

extern "C" {
#include "devices/serial.h"
#include "arch/io.h"
}

namespace {
// Пара хранит адрес порта и записанный байт в порядке, удобном для сравнения.
using Write = std::pair<uint16_t, uint8_t>;
constexpr std::array<uint16_t, 4> ports = {COM1, COM2, COM3, COM4};
// Базовая конфигурация 8N1 используется во всех тестах, кроме проверки форматов.
constexpr serial_config_t config = {115200, SERIAL_DATA_8B, SERIAL_STOP_1B, SERIAL_PARITY_NONE};
// Лимит опросов LSR соответствует ожидаемому тайм-ауту драйвера.
constexpr uint32_t timeout = 2000000;

// Состояние UART: сценарий чтения LSR, принятый байт и журнал записи.
struct Uart {
    // Биты THRE и TEMT по умолчанию установлены: передатчик свободен.
    uint8_t lsr = 0x60;
    uint8_t rx = 0;
    // Очередь задаёт последовательные ответы LSR; после её исчерпания используется lsr.
    std::deque<uint8_t> script;
    uint32_t polls = 0;
    uint32_t data_reads = 0;
    // Номер опроса, на котором имитируется отмена; ноль отключает этот сценарий.
    uint32_t abort_at = 0;
    serial_status_t abort_status = SIO_OK;
};
// Каждый COM-порт имеет собственное состояние, а журнал записей общий.
std::array<Uart, 4> uart;
std::vector<Write> writes;
uint32_t unexpected_reads;

// По базовому адресу выбираем соответствующий экземпляр UART.
Uart &Device(uint16_t port) {
    for (size_t i = 0; i < ports.size(); ++i) {
        if (ports[i] == port) {
            return uart[i];
        }
    }
    ADD_FAILURE() << "Unknown UART: " << port;
    return uart[0];
}
} // namespace

// Подмена чтения регистров без выполнения привилегированных инструкций.
extern "C" uint8_t inb(uint16_t port) {
    for (auto base : ports) {
        auto &dev = Device(base);
        // LSR расположен по смещению 5 относительно базового адреса.
        if (port == base + 5) {
            ++dev.polls;
            // Синхронно моделируем запрос отмены во время ожидания FIFO.
            if (dev.abort_at != 0 && dev.polls == dev.abort_at) {
                dev.abort_status = serial_abort_write(base);
            }
            // Сценарий позволяет воспроизводить переходы готовности без реального ожидания.
            if (!dev.script.empty()) {
                auto value = dev.script.front();
                dev.script.pop_front();
                return value;
            }
            return dev.lsr;
        }
        // Чтение базового порта моделирует получение байта из регистра RBR.
        if (port == base) {
            ++dev.data_reads;
            return dev.rx;
        }
    }
    // Неожиданные обращения проверяются при завершении теста.
    ++unexpected_reads;
    return 0;
}

// Порядок аргументов соответствует настоящему arch/io.h: значение, порт.
extern "C" void outb(uint8_t val, uint16_t port) {
    writes.emplace_back(port, val);
}

class SerialTest : public ::testing::Test {
protected:
    void SetUp() override {
        // Закрываем порты через публичный API, не обращаясь к static-переменным драйвера.
        Reset();
    }

    void TearDown() override {
        EXPECT_EQ(unexpected_reads, 0u);
        Reset();
    }

    void Reset() {
        // Сначала делаем передатчики готовыми, чтобы закрытие не ждало тайм-аута.
        uart = {};
        for (auto port : ports) {
            auto status = serial_close(port);
            EXPECT_TRUE(status == SIO_OK || status == SIO_NOTOPEN);
        }
        // Удаляем побочные эффекты закрытия перед следующим сценарием.
        uart = {};
        writes.clear();
        unexpected_reads = 0;
    }

    // Открываем порт и отделяем записи инициализации от проверяемой операции.
    void Open(uint16_t port = COM1) {
        ASSERT_EQ(serial_init(port, config), SIO_OK);
        writes.clear();
    }

    // Проверяем все семь записей и их порядок при программировании UART.
    void ExpectInit(uint16_t port, uint16_t divisor, uint8_t lcr) {
        // IER, DLAB, DLL/DLM, LCR, FCR и MCR должны программироваться в этом порядке.
        EXPECT_EQ(writes, (std::vector<Write>{{port + 1, 0}, {port + 3, 0x80},
                                             {port, divisor & 0xff}, {port + 1, divisor >> 8},
                                             {port + 3, lcr}, {port + 2, 0xc7},
                                             {port + 4, 0x0b}}));
    }
};

// Проверяем адреса всех поддерживаемых COM-портов.
TEST_F(SerialTest, InitAllPorts) {
    for (auto port : ports) {
        // При ошибке GoogleTest укажет базовый адрес проверяемого порта.
        SCOPED_TRACE(port);
        writes.clear();
        ASSERT_EQ(serial_init(port, config), SIO_OK);
        ExpectInit(port, 1, 3);
    }
}

// Проверяем делители всех разрешённых скоростей, включая старший байт.
TEST_F(SerialTest, SupportedBaudRates) {
    for (uint32_t baud : {110, 300, 600, 1200, 2400, 4800, 9600, 14400, 19200,
                          38400, 57600, 115200}) {
        SCOPED_TRACE(baud);
        auto cfg = config;
        cfg.baud_rate = baud;
        writes.clear();
        ASSERT_EQ(serial_init(COM1, cfg), SIO_OK);
        // Делитель вычисляется целочисленно относительно базовой скорости 115200.
        ExpectInit(COM1, static_cast<uint16_t>(115200u / baud), 3);
        ASSERT_EQ(serial_close(COM1), SIO_OK);
    }
}

// Проверяем все допустимые сочетания длины слова, стоп-битов и чётности.
TEST_F(SerialTest, LineControlFormats) {
    for (auto data : {SERIAL_DATA_5B, SERIAL_DATA_6B, SERIAL_DATA_7B, SERIAL_DATA_8B}) {
        for (auto stop : {SERIAL_STOP_1B, SERIAL_STOP_1_5B, SERIAL_STOP_2B}) {
            for (auto parity : {SERIAL_PARITY_NONE, SERIAL_PARITY_ODD, SERIAL_PARITY_EVEN,
                                SERIAL_PARITY_MARK, SERIAL_PARITY_SPACE}) {
                writes.clear();
                // При пяти битах данных допустимы 1,5 стоп-бита, при остальных — два.
                const bool valid = stop == SERIAL_STOP_1B ||
                    (stop == SERIAL_STOP_1_5B && data == SERIAL_DATA_5B) ||
                    (stop == SERIAL_STOP_2B && data != SERIAL_DATA_5B);
                auto status = serial_init(COM1, {9600, data, stop, parity});
                // Некорректный формат должен отклоняться до программирования регистров.
                if (!valid) {
                    EXPECT_EQ(status, SIO_BADPARM);
                    EXPECT_TRUE(writes.empty());
                    continue;
                }
                ASSERT_EQ(status, SIO_OK);
                // Бит 2 LCR кодирует увеличенную длительность стопового интервала.
                ExpectInit(COM1, 12, static_cast<uint8_t>(data | parity |
                           (stop == SERIAL_STOP_1B ? 0 : 4)));
                ASSERT_EQ(serial_close(COM1), SIO_OK);
            }
        }
    }
}

// Недопустимые скорости не должны приводить к записи в регистры.
TEST_F(SerialTest, InvalidBaudRates) {
    for (uint32_t baud : {0u, 1u, 111u, 115201u, 230400u, UINT32_MAX}) {
        auto cfg = config;
        cfg.baud_rate = baud;
        EXPECT_EQ(serial_init(COM1, cfg), SIO_BADPARM);
    }
    EXPECT_TRUE(writes.empty());
    // После ошибочных запросов порт должен оставаться доступным для открытия.
    ASSERT_NO_FATAL_FAILURE(Open());
}

// Повторное открытие не должно перепрограммировать работающий UART.
TEST_F(SerialTest, DuplicateOpen) {
    ASSERT_NO_FATAL_FAILURE(Open());
    EXPECT_EQ(serial_init(COM1, config), SIO_OPENFAIL);
    EXPECT_TRUE(writes.empty());
}

// Все операции с неизвестным портом возвращают ошибку без аппаратного доступа.
TEST_F(SerialTest, InvalidPort) {
    char c = 'x';
    EXPECT_EQ(serial_init(0, config), SIO_BADPORT);
    EXPECT_EQ(serial_close(0), SIO_BADPORT);
    EXPECT_EQ(serial_putc(0, c), SIO_BADPORT);
    EXPECT_EQ(serial_puts(0, "x"), SIO_BADPORT);
    EXPECT_EQ(serial_write(0, &c, 1), SIO_BADPORT);
    EXPECT_EQ(serial_getc(0, &c), SIO_BADPORT);
    EXPECT_EQ(serial_abort_write(0), SIO_BADPORT);
    // При ошибке приёма выходной символ не должен изменяться.
    EXPECT_EQ(c, 'x');
    EXPECT_TRUE(writes.empty());
}

// Закрытый порт не допускает передачу, приём или отмену записи.
TEST_F(SerialTest, ClosedPort) {
    char c = 'x';
    EXPECT_EQ(serial_close(COM1), SIO_NOTOPEN);
    EXPECT_EQ(serial_putc(COM1, c), SIO_NOTOPEN);
    EXPECT_EQ(serial_puts(COM1, ""), SIO_NOTOPEN);
    EXPECT_EQ(serial_write(COM1, &c, 0), SIO_NOTOPEN);
    EXPECT_EQ(serial_getc(COM1, &c), SIO_NOTOPEN);
    EXPECT_EQ(serial_abort_write(COM1), SIO_NOTOPEN);
    EXPECT_EQ(c, 'x');
    EXPECT_TRUE(writes.empty());
    EXPECT_EQ(Device(COM1).polls, 0u);
}

// Нулевые указатели отклоняются даже при нулевой длине записи.
TEST_F(SerialTest, NullArguments) {
    ASSERT_NO_FATAL_FAILURE(Open());
    EXPECT_EQ(serial_puts(COM1, nullptr), SIO_BADPARM);
    EXPECT_EQ(serial_write(COM1, nullptr, 0), SIO_BADPARM);
    EXPECT_EQ(serial_getc(COM1, nullptr), SIO_BADPARM);
    EXPECT_TRUE(writes.empty());
    EXPECT_EQ(Device(COM1).polls, 0u);
}

// Закрытие ждёт TEMT (бит 6), а не только THRE (бит 5).
TEST_F(SerialTest, CloseWaitsAndResetsRegisters) {
    ASSERT_NO_FATAL_FAILURE(Open());
    // THRE без TEMT недостаточен; готовность появляется на третьем опросе.
    Device(COM1).script = {0x20, 0, 0x40};
    EXPECT_EQ(serial_close(COM1), SIO_OK);
    EXPECT_EQ(Device(COM1).polls, 3u);
    // Закрытие отключает прерывания, очищает FIFO и сбрасывает MCR.
    EXPECT_EQ(writes, (std::vector<Write>{{COM1 + 1, 0}, {COM1 + 2, 6}, {COM1 + 4, 0}}));
    EXPECT_EQ(serial_close(COM1), SIO_NOTOPEN);
    ASSERT_NO_FATAL_FAILURE(Open());
}

// Текущий контракт: закрытие завершает работу даже после тайм-аута TEMT.
TEST_F(SerialTest, CloseTimeoutStillCloses) {
    ASSERT_NO_FATAL_FAILURE(Open());
    // Постоянно сброшенный TEMT заставляет исчерпать весь лимит опросов.
    Device(COM1).lsr = 0;
    EXPECT_EQ(serial_close(COM1), SIO_OK);
    EXPECT_EQ(Device(COM1).polls, timeout);
    EXPECT_EQ(writes, (std::vector<Write>{{COM1 + 1, 0}, {COM1 + 2, 6}, {COM1 + 4, 0}}));
    EXPECT_EQ(serial_putc(COM1, 'x'), SIO_NOTOPEN);
}

// Передача одного байта не преобразует перевод строки.
TEST_F(SerialTest, PutcRawBytes) {
    ASSERT_NO_FATAL_FAILURE(Open());
    // Включаем граничные значения байта для проверки знакового char.
    for (uint8_t byte : {0, 10, 127, 128, 255}) {
        ASSERT_EQ(serial_putc(COM1, static_cast<char>(byte)), SIO_OK);
    }
    EXPECT_EQ(writes, (std::vector<Write>{{COM1, 0}, {COM1, 10}, {COM1, 127},
                                         {COM1, 128}, {COM1, 255}}));
}

// Передача ожидает THRE; один лишь TEMT не разрешает запись.
TEST_F(SerialTest, PutcWaitsForReady) {
    ASSERT_NO_FATAL_FAILURE(Open());
    // TEMT отдельно не удовлетворяет условию готовности регистра передачи.
    Device(COM1).script = {0x40, 0, 0x20};
    EXPECT_EQ(serial_putc(COM1, 'A'), SIO_OK);
    EXPECT_EQ(Device(COM1).polls, 3u);
    EXPECT_EQ(writes, (std::vector<Write>{{COM1, 'A'}}));
}

// При тайм-ауте байт не отправляется; следующая попытка может быть успешной.
TEST_F(SerialTest, PutcTimeoutAndRecovery) {
    ASSERT_NO_FATAL_FAILURE(Open());
    Device(COM1).lsr = 0;
    EXPECT_EQ(serial_putc(COM1, 'A'), SIO_WRITETIMEOUT);
    EXPECT_EQ(Device(COM1).polls, timeout);
    EXPECT_TRUE(writes.empty());
    // Восстанавливаем THRE без повторной инициализации порта.
    Device(COM1).lsr = 0x20;
    EXPECT_EQ(serial_putc(COM1, 'B'), SIO_OK);
    EXPECT_EQ(writes, (std::vector<Write>{{COM1, 'B'}}));
}

// Строковая запись преобразует LF в CRLF и не отправляет завершающий NUL.
TEST_F(SerialTest, PutsTranslatesNewlines) {
    ASSERT_NO_FATAL_FAILURE(Open());
    EXPECT_EQ(serial_puts(COM1, "A\nB\n"), SIO_OK);
    EXPECT_EQ(writes, (std::vector<Write>{{COM1, 'A'}, {COM1, '\r'}, {COM1, '\n'},
                                         {COM1, 'B'}, {COM1, '\r'}, {COM1, '\n'}}));
}

// Пустая строка и буфер нулевой длины не обращаются к UART.
TEST_F(SerialTest, EmptyWrites) {
    ASSERT_NO_FATAL_FAILURE(Open());
    EXPECT_EQ(serial_puts(COM1, ""), SIO_OK);
    EXPECT_EQ(serial_write(COM1, "x", 0), SIO_OK);
    EXPECT_TRUE(writes.empty());
    EXPECT_EQ(Device(COM1).polls, 0u);
}

// Запись по длине сохраняет NUL и старшие биты, но также преобразует LF.
TEST_F(SerialTest, WriteBinaryAndNewline) {
    ASSERT_NO_FATAL_FAILURE(Open());
    // Последний байт X находится за пределами переданной длины.
    const uint8_t bytes[] = {0, 0xff, '\n', 0x80, 'X'};
    EXPECT_EQ(serial_write(COM1, bytes, 4), SIO_OK);
    EXPECT_EQ(writes, (std::vector<Write>{{COM1, 0}, {COM1, 255}, {COM1, '\r'},
                                         {COM1, '\n'}, {COM1, 128}}));
}

// Ошибка посередине строки прекращает передачу оставшихся символов.
TEST_F(SerialTest, PutsStopsOnTimeout) {
    ASSERT_NO_FATAL_FAILURE(Open());
    // Первый символ проходит, затем передатчик остаётся занятым.
    Device(COM1).script = {0x20};
    Device(COM1).lsr = 0;
    EXPECT_EQ(serial_puts(COM1, "ABC"), SIO_WRITETIMEOUT);
    EXPECT_EQ(writes, (std::vector<Write>{{COM1, 'A'}}));
}

// Если CR не отправлен, LF и последующие байты также не отправляются.
TEST_F(SerialTest, WriteStopsOnCarriageReturnTimeout) {
    ASSERT_NO_FATAL_FAILURE(Open());
    Device(COM1).lsr = 0;
    EXPECT_EQ(serial_write(COM1, "\nX", 2), SIO_WRITETIMEOUT);
    EXPECT_TRUE(writes.empty());
}

// Ошибка отправки LF после успешного CR возвращается вызывающему коду.
TEST_F(SerialTest, WriteStopsOnLineFeedTimeout) {
    ASSERT_NO_FATAL_FAILURE(Open());
    // Единственный готовый ответ позволяет отправить CR, но не LF.
    Device(COM1).script = {0x20};
    Device(COM1).lsr = 0;
    EXPECT_EQ(serial_write(COM1, "\nX", 2), SIO_WRITETIMEOUT);
    EXPECT_EQ(writes, (std::vector<Write>{{COM1, '\r'}}));
}

// При отсутствии DR выходной параметр остаётся неизменным.
TEST_F(SerialTest, GetcNoData) {
    ASSERT_NO_FATAL_FAILURE(Open());
    char c = 'x';
    EXPECT_EQ(serial_getc(COM1, &c), SIO_NODATA);
    EXPECT_EQ(c, 'x');
    // Без бита DR достаточно одного чтения LSR; RBR читать нельзя.
    EXPECT_EQ(Device(COM1).polls, 1u);
    EXPECT_EQ(Device(COM1).data_reads, 0u);
    EXPECT_TRUE(writes.empty());
}

// Приём сохраняет все восемь бит, включая NUL и 0xff.
TEST_F(SerialTest, GetcAllBytes) {
    ASSERT_NO_FATAL_FAILURE(Open());
    // Бит DR сообщает о наличии принятого байта.
    Device(COM1).lsr = 1;
    for (unsigned byte = 0; byte < 256; ++byte) {
        Device(COM1).rx = static_cast<uint8_t>(byte);
        char c = 0;
        ASSERT_EQ(serial_getc(COM1, &c), SIO_OK);
        // Преобразование к uint8_t исключает зависимость от знаковости char.
        EXPECT_EQ(static_cast<uint8_t>(c), byte);
    }
    EXPECT_EQ(Device(COM1).data_reads, 256u);
    EXPECT_TRUE(writes.empty());
}

// Отмена до передачи действует однократно и не читает LSR.
TEST_F(SerialTest, AbortBeforeWrite) {
    ASSERT_NO_FATAL_FAILURE(Open());
    EXPECT_EQ(serial_abort_write(COM1), SIO_OK);
    EXPECT_EQ(serial_putc(COM1, 'A'), SIO_ABORT_WRITE);
    EXPECT_EQ(Device(COM1).polls, 0u);
    EXPECT_TRUE(writes.empty());
    // Флаг отмены уже потреблён предыдущей попыткой записи.
    EXPECT_EQ(serial_putc(COM1, 'B'), SIO_OK);
    EXPECT_EQ(writes, (std::vector<Write>{{COM1, 'B'}}));
}

// Отмена во время ожидания FIFO моделируется без потоков и гонок данных.
TEST_F(SerialTest, AbortDuringPolling) {
    ASSERT_NO_FATAL_FAILURE(Open());
    auto &dev = Device(COM1);
    dev.lsr = 0;
    // Отмена происходит точно на третьем чтении LSR.
    dev.abort_at = 3;
    EXPECT_EQ(serial_putc(COM1, 'A'), SIO_ABORT_WRITE);
    EXPECT_EQ(dev.abort_status, SIO_OK);
    EXPECT_EQ(dev.polls, 3u);
    EXPECT_TRUE(writes.empty());
    dev.lsr = 0x20;
    EXPECT_EQ(serial_putc(COM1, 'B'), SIO_OK);
}

// Отмена записи распространяется на строковый и буферный API.
TEST_F(SerialTest, AbortPropagatesToBulkWrites) {
    ASSERT_NO_FATAL_FAILURE(Open());
    EXPECT_EQ(serial_abort_write(COM1), SIO_OK);
    EXPECT_EQ(serial_puts(COM1, "\nX"), SIO_ABORT_WRITE);
    EXPECT_EQ(serial_abort_write(COM1), SIO_OK);
    EXPECT_EQ(serial_write(COM1, "X", 1), SIO_ABORT_WRITE);
    EXPECT_TRUE(writes.empty());
}

// Состояние отмены и закрытия одного порта не влияет на другой.
TEST_F(SerialTest, PortsAreIndependent) {
    ASSERT_NO_FATAL_FAILURE(Open(COM1));
    ASSERT_NO_FATAL_FAILURE(Open(COM2));
    // Отмена COM1 не должна затрагивать передачу через COM2.
    EXPECT_EQ(serial_abort_write(COM1), SIO_OK);
    EXPECT_EQ(serial_putc(COM2, 'B'), SIO_OK);
    EXPECT_EQ(serial_putc(COM1, 'A'), SIO_ABORT_WRITE);
    EXPECT_EQ(writes, (std::vector<Write>{{COM2, 'B'}}));
    EXPECT_EQ(serial_close(COM1), SIO_OK);
    EXPECT_EQ(serial_putc(COM2, 'C'), SIO_OK);
    // Повторное открытие COM1 должно восстановить возможность передачи.
    ASSERT_NO_FATAL_FAILURE(Open(COM1));
    EXPECT_EQ(serial_putc(COM1, 'D'), SIO_OK);
}
