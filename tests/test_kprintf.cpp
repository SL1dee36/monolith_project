/**
 * @file test_kprintf.cpp
 * @brief Модульные host-тесты форматированного вывода ядра (`src/devices/kprintf.c`).
 *
 * @details
 * Зачем нужен этот файл:
 *   Проверяет `kputc`, `kprint` и `kprintf` со всеми поддерживаемыми спецификаторами
 *   (`%c`, `%s`, `%d`, `%i`, `%u`, `%x`, `%X`, `%p`, `%%`), модификаторами длины (`l`, `ll`, `z`),
 *   шириной поля, заполнением нулями (`%08x`), преобразованием `\n` в `\r\n` для UART
 *   и дублированием вывода в графический терминал.
 *
 * Как устроены моки (заглушки):
 *   - `serial_putc()` перехватывает все байты, отправляемые в `COM1`, сохраняя их в
 *     строку `output` и проверяя номер порта.
 *   - API графического терминала (`terminal_is_initialized`, `terminal_putc`) подменены
 *     буфером `terminal_output`, чтобы не тянуть драйвер фреймбуфера.
 */

#include <gtest/gtest.h>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

extern "C" {
#include "devices/kprintf.h"
#include "devices/serial.h"
#include "drivers/terminal.h"
}

namespace {
// Сохраняем каждый переданный байт, включая NUL и управляющие символы.
std::string output;
std::vector<uint16_t> ports;
serial_status_t tx_status;

// Состояние графического терминала и принятые им символы независимы от UART.
bool terminal_ready;
std::string terminal_output;

// Атрибут format(printf) проверяет стандартный printf, а не диалект ядра.
// Для намеренно некорректных форматов используем указатель без этого атрибута.
using RawPrintf = void (*)(const char *, ...);
RawPrintf volatile raw_printf = kprintf;

class KprintfTest : public ::testing::Test {
protected:
    void SetUp() override {
        output.clear();
        ports.clear();
        tx_status = SIO_OK;
        // Старые сценарии проверяют UART при выключенном графическом выводе.
        terminal_ready = false;
        terminal_output.clear();
    }

    void TearDown() override {
        if (!terminal_ready) {
            EXPECT_TRUE(terminal_output.empty());
        }
        // Каждый байт, в том числе добавленный CR, должен идти только в COM1.
        EXPECT_EQ(output.size(), ports.size());
        for (auto port : ports) {
            EXPECT_EQ(static_cast<uint16_t>(COM1), port);
        }
    }
};
} // namespace

// Подменяем границу UART: реальный serial.c и инструкции I/O не нужны.
extern "C" serial_status_t serial_putc(uint16_t port, char c) {
    ports.push_back(port);
    output.push_back(c);
    return tx_status;
}

// Подменяем публичный API терминала, не подключая framebuffer и драйвер.
extern "C" bool terminal_is_initialized(void) {
    return terminal_ready;
}

// Сохраняем исходный символ: преобразование LF в CRLF выполняется только для UART.
extern "C" void terminal_putc(char c) {
    terminal_output.push_back(c);
}

namespace {
TEST_F(KprintfTest, TerminalNotInitialized) {
    kprintf("A\n%d", 7);
    EXPECT_EQ("A\r\n7", output);
    EXPECT_TRUE(terminal_output.empty());
}

TEST_F(KprintfTest, TerminalReceivesOriginalBytes) {
    terminal_ready = true;
    // В графический терминал передаётся LF без дополнительного CR.
    kputc('A');
    kputc('\n');
    kputc('\0');
    kputc('\r');
    EXPECT_EQ(std::string("A\r\n\0\r", 5), output);
    EXPECT_EQ(std::string("A\n\0\r", 4), terminal_output);
}

TEST_F(KprintfTest, TerminalFormattedOutput) {
    terminal_ready = true;
    // Оба канала получают результат одного форматирования, включая отступы.
    kprint("start\n");
    kprintf("%05d:%s:%%\n", -42, "ok");
    EXPECT_EQ("start\r\n-0042:ok:%\r\n", output);
    EXPECT_EQ("start\n-0042:ok:%\n", terminal_output);
}

TEST_F(KprintfTest, TerminalOutputDespiteSerialFailure) {
    terminal_ready = true;
    tx_status = SIO_WRITETIMEOUT;
    // Ошибка UART не должна препятствовать выводу в графический терминал.
    kprintf("A\n%d", 7);
    EXPECT_EQ("A\r\n7", output);
    EXPECT_EQ("A\n7", terminal_output);
}

TEST_F(KprintfTest, PutcBinaryBytes) {
    // NUL не является терминатором при непосредственном выводе символа.
    kputc('A');
    kputc('\0');
    kputc(static_cast<char>(0xFF));
    EXPECT_EQ(std::string("A\0\xFF", 3), output);
}

TEST_F(KprintfTest, PutcNewlines) {
    // LF расширяется до CRLF; уже существующий CR не удаляется.
    kputc('\n');
    kputc('\r');
    kputc('\n');
    EXPECT_EQ("\r\n\r\r\n", output);
}

TEST_F(KprintfTest, PrintStrings) {
    // Пустая строка ничего не выводит, NULL заменяется диагностическим текстом.
    kprint("");
    EXPECT_TRUE(output.empty());
    kprint(nullptr);
    kprint("a\nb\0ignored");
    EXPECT_EQ("(null)a\r\nb", output);
}

TEST_F(KprintfTest, NullAndEmptyFormat) {
    raw_printf(nullptr);
    raw_printf("");
    EXPECT_TRUE(output.empty());
}

TEST_F(KprintfTest, LiteralAndPercent) {
    // %% не извлекает аргумент; следующий %d должен получить первое число.
    kprintf("progress: 100%%\n%d", 7);
    EXPECT_EQ("progress: 100%\r\n7", output);
}

TEST_F(KprintfTest, CharacterAndString) {
    // %c извлекает int вследствие стандартного продвижения аргументов varargs.
    kprintf("%c:%s:%c", 'A', "kernel", '\n');
    EXPECT_EQ("A:kernel:\r\n", output);
}

TEST_F(KprintfTest, NullStringAndEmbeddedNul) {
    raw_printf("[%s][%s][%c]", static_cast<const char *>(nullptr), "ab\0cd", 0);
    EXPECT_EQ(std::string("[(null)][ab][\0]", 15), output);
}

TEST_F(KprintfTest, SignedInt) {
    kprintf("%d %i %d %i", 0, -42, std::numeric_limits<int>::min(),
            std::numeric_limits<int>::max());
    EXPECT_EQ("0 -42 " + std::to_string(std::numeric_limits<int>::min()) + " " +
                  std::to_string(std::numeric_limits<int>::max()), output);
}

TEST_F(KprintfTest, UnsignedIntAndHex) {
    // %x и %X не добавляют префикс 0x и различаются регистром цифр A–F.
    kprintf("%u %u %x %X %x", 0U, std::numeric_limits<unsigned int>::max(),
            0xABCDEFU, 0xABCDEFU, 0U);
    EXPECT_EQ("0 " + std::to_string(std::numeric_limits<unsigned int>::max()) +
                  " abcdef ABCDEF 0", output);
}

TEST_F(KprintfTest, LongModifiers) {
    // Передаём именно long и unsigned long, соответствующие va_arg в модуле.
    const long lo = std::numeric_limits<long>::min();
    const unsigned long hi = std::numeric_limits<unsigned long>::max();
    kprintf("%ld %li %lu %lx %lX", lo, 12L, hi, 0xABUL, 0xABUL);
    EXPECT_EQ(std::to_string(lo) + " 12 " + std::to_string(hi) + " ab AB", output);
}

TEST_F(KprintfTest, LongLongModifiers) {
    // INT64_MIN нельзя безопасно преобразовать в модуль обычным отрицанием.
    const auto lo = std::numeric_limits<long long>::min();
    const auto hi = std::numeric_limits<unsigned long long>::max();
    kprintf("%lld %lli %llu %llx %llX", lo, -1LL, hi, hi, hi);
    EXPECT_EQ(std::to_string(lo) + " -1 " + std::to_string(hi) +
                  " ffffffffffffffff FFFFFFFFFFFFFFFF", output);
}

TEST_F(KprintfTest, SizeModifiers) {
    // Для знакового z реализация извлекает ptrdiff_t, для остальных — size_t.
    const auto lo = std::numeric_limits<std::ptrdiff_t>::min();
    const auto hi = std::numeric_limits<std::size_t>::max();
    kprintf("%zd %zi %zu %zx %zX", lo, std::ptrdiff_t{9}, hi,
            std::size_t{0xAB}, std::size_t{0xAB});
    EXPECT_EQ(std::to_string(lo) + " 9 " + std::to_string(hi) + " ab AB", output);
}

TEST_F(KprintfTest, PointerFormat) {
    // Адрес используется только как число: разыменования указателя нет.
    auto *ptr = reinterpret_cast<void *>(uintptr_t{0xABCDEF});
    kprintf("%p %p", ptr, static_cast<void *>(nullptr));
    EXPECT_EQ("0xabcdef 0x0", output);
}

TEST_F(KprintfTest, SpacePadding) {
    // Ширина включает знак и префикс, но не ограничивает длину результата.
    kprintf("[%6d][%5u][%5x][%2d]", -42, 12U, 0xABU, 1234);
    EXPECT_EQ("[   -42][   12][   ab][1234]", output);
}

TEST_F(KprintfTest, ZeroPadding) {
    // Минус выводится перед нулями, а не после них.
    kprintf("[%06d][%05u][%06X][%03d]", -42, 12U, 0xABU, 1234);
    EXPECT_EQ("[-00042][00012][0000AB][1234]", output);
}

TEST_F(KprintfTest, PointerPadding) {
    // Нулевое заполнение указателя — расширение данного форматтера.
    auto *ptr = reinterpret_cast<void *>(uintptr_t{0xAB});
    raw_printf("[%8p][%08p]", ptr, ptr);
    EXPECT_EQ("[    0xab][0x0000ab]", output);
}

TEST_F(KprintfTest, StringAndCharacterPadding) {
    // Для строк и символов флаг 0 игнорируется: отступ всегда пробельный.
    raw_printf("[%5s][%05s][%3c][%03c][%2s]", "ab", "ab", 'X', 'Y', "long");
    EXPECT_EQ("[   ab][   ab][  X][  Y][long]", output);
}

TEST_F(KprintfTest, NullStringPadding) {
    raw_printf("[%8s]", static_cast<const char *>(nullptr));
    EXPECT_EQ("[  (null)]", output);
}

TEST_F(KprintfTest, WidthBoundaries) {
    // Проверяем предел 1024 и насыщение при чтении очень длинной ширины.
    for (const char *format : {"%1023u", "%1024u", "%1025u",
                               "%999999999999999999999999999999u"}) {
        SCOPED_TRACE(format);
        output.clear();
        ports.clear();
        raw_printf(format, 7U);
        const size_t width = std::string(format) == "%1023u" ? 1023U : 1024U;
        EXPECT_EQ(std::string(width - 1, ' ') + "7", output);
    }
}

TEST_F(KprintfTest, ZeroWidthSaturation) {
    raw_printf("%099999999999999999999999999999d", -1);
    EXPECT_EQ("-" + std::string(1022, '0') + "1", output);
}

TEST_F(KprintfTest, MixedArguments) {
    // Смешение типов обнаруживает неверное продвижение va_list между полями.
    kprintf("%d|%llu|%s|%zx|%c|%%|%ld", -2, 1234567890123ULL, "ok",
            std::size_t{0xFF}, '!', 42L);
    EXPECT_EQ("-2|1234567890123|ok|ff|!|%|42", output);
}

TEST_F(KprintfTest, UnknownFormatStopsParsing) {
    // После неизвестного формата остаток выводится буквально, без чтения va_arg.
    raw_printf("%d:%q:%s:%d:%%\n", 7);
    EXPECT_EQ("7:%q:%s:%d:%%\r\n", output);
}

TEST_F(KprintfTest, UnsupportedFlagsAndSpecifiers) {
    // Не передаём аргументы: неподдерживаемый формат не должен их извлекать.
    for (const char *format : {"%f:%d", "%o:%d", "%n:%d", "%+d:%d", "%-5d:%d",
                               "%#x:%d", "%.2s:%d", "%hd:%d", "%*d:%d"}) {
        SCOPED_TRACE(format);
        output.clear();
        ports.clear();
        raw_printf(format);
        EXPECT_EQ(format, output);
    }
}

TEST_F(KprintfTest, InvalidLengthAndPercentOptions) {
    // Модификаторы длины допустимы только для целочисленных спецификаторов.
    for (const char *format : {"%ls:%d", "%lc:%d", "%lp:%d", "%z%:%d",
                               "%5%:%d", "%0%:%d", "%lls:%d"}) {
        SCOPED_TRACE(format);
        output.clear();
        ports.clear();
        raw_printf(format);
        EXPECT_EQ(format, output);
    }
}

TEST_F(KprintfTest, IncompleteFormat) {
    // Конец строки после %, ширины или модификатора сохраняется буквально.
    for (const char *format : {"end%", "end%0", "end%123", "end%l", "end%ll",
                               "end%z", "end%012ll"}) {
        SCOPED_TRACE(format);
        output.clear();
        ports.clear();
        raw_printf(format);
        EXPECT_EQ(format, output);
    }
}

TEST_F(KprintfTest, SerialFailureDoesNotStopOutput) {
    // API возвращает void и игнорирует статус UART: фиксируем попытки передачи.
    tx_status = SIO_WRITETIMEOUT;
    kprintf("A\n%d", 7);
    EXPECT_EQ("A\r\n7", output);
}
} // namespace
