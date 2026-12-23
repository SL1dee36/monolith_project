/**
 * @file test_conv.cpp
 * @brief Модульные host-тесты преобразования 64-битных чисел в строки (`src/lib/conv.c`).
 *
 * @details
 * Зачем нужен этот файл:
 *   Проверяет `conv_u64_to_hex`, `conv_u64_to_dec` и `conv_i64_to_dec` на граничных
 *   значениях (`0`, `UINT64_MAX`, `INT64_MIN`, `INT64_MAX`), при недостаточном размере
 *   буфера и при передаче `NULL`.
 *
 * Как работают проверки:
 *   - Результаты сравниваются со стандартным `std::snprintf` / `std::to_string` на хосте.
 *   - Используется канареечный байт (`kCanary = 0x7E`), чтобы гарантировать, что функции
 *     не записывают ни одного лишнего байта за пределы выведенной строки и буфера.
 */

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

// C linkage: библиотека компилируется как C, а тесты — как C++.
extern "C" {
#include "lib/conv.h"
}

namespace {

// Защитный байт позволяет обнаружить нежелательную запись в буфер.
constexpr unsigned char kCanary = 0x7E;

// Заполняем весь буфер защитным значением перед вызовом функции.
template <std::size_t N>
void FillCanary(std::array<char, N>& buffer) {
    buffer.fill(static_cast<char>(kCanary));
}

// Проверяем неизменность байтов в полуинтервале [begin, end).
template <std::size_t N>
void ExpectCanary(const std::array<char, N>& buffer,
                  std::size_t begin,
                  std::size_t end) {
    // Сначала проверяем границы самого вспомогательного тестового обхода.
    ASSERT_LE(begin, end);
    ASSERT_LE(end, N);
    for (std::size_t i = begin; i < end; ++i) {
        EXPECT_EQ(static_cast<unsigned char>(buffer[i]), kCanary)
            << "Canary was overwritten at index " << i;
    }
}

// Эталонное HEX-преобразование средствами стандартной библиотеки.
std::string ExpectedHex(std::uint64_t value) {
    // Формат задаёт префикс 0x и прописные цифры без дополнения нулями.
    char buffer[CONV_HEX_STR_MAX] = {};
    std::snprintf(buffer, sizeof(buffer), "0x%llX",
                  static_cast<unsigned long long>(value));
    return buffer;
}

// Эталонное десятичное представление беззнакового числа.
std::string ExpectedUnsignedDecimal(std::uint64_t value) {
    return std::to_string(value);
}

// Эталонное десятичное представление знакового числа.
std::string ExpectedSignedDecimal(std::int64_t value) {
    return std::to_string(value);
}

// -----------------------------------------------------------------------------
// conv_u64_to_hex
// -----------------------------------------------------------------------------

struct U64HexCase {
    std::uint64_t value;
    const char* expected;
};

class ConvU64ToHexTest : public testing::TestWithParam<U64HexCase> {};

// Для каждого параметра проверяем строку, возвращаемую длину, терминатор и защитные байты.
TEST_P(ConvU64ToHexTest, ConvertsValueAndReturnsLengthWithoutNullTerminator) {
    std::array<char, CONV_HEX_STR_MAX + 8> buffer;
    FillCanary(buffer);

    // Каждый набор параметров выполняется как отдельный экземпляр GoogleTest.
    const auto& param = GetParam();
    const std::size_t length =
        conv_u64_to_hex(param.value, buffer.data(), buffer.size());

    // Сравниваем содержимое строки с заранее заданным эталоном.
    EXPECT_STREQ(param.expected, buffer.data());
    // Возвращаемая длина не включает завершающий нулевой символ.
    EXPECT_EQ(std::strlen(param.expected), length);
    EXPECT_EQ('\0', buffer[length]);
    // Байты после терминатора должны остаться неизменными.
    ExpectCanary(buffer, length + 1, buffer.size());
}

// Регистрируем отдельный экземпляр теста для каждой пары входа и ожидаемой строки.
INSTANTIATE_TEST_SUITE_P(
    RepresentativeValues,
    ConvU64ToHexTest,
    testing::Values(
        U64HexCase{0, "0x0"},
        U64HexCase{1, "0x1"},
        U64HexCase{9, "0x9"},
        U64HexCase{10, "0xA"},
        // Граница одной HEX-цифры: следующее значение требует уже двух цифр.
        U64HexCase{15, "0xF"},
        U64HexCase{16, "0x10"},
        // Переход через границу байта проверяет перенос в следующий разряд.
        U64HexCase{255, "0xFF"},
        U64HexCase{256, "0x100"},
        U64HexCase{0xFFF32AAULL, "0xFFF32AA"},
        U64HexCase{0xDEADBEEFULL, "0xDEADBEEF"},
        // Старший нулевой полубайт не должен появляться в строке.
        U64HexCase{0x0123456789ABCDEFULL, "0x123456789ABCDEF"},
        // Установленный бит 63 не должен интерпретироваться как знак.
        U64HexCase{0x8000000000000000ULL, "0x8000000000000000"},
        U64HexCase{0xFFFFFFFF00000000ULL, "0xFFFFFFFF00000000"},
        U64HexCase{std::numeric_limits<std::uint64_t>::max(),
                   "0xFFFFFFFFFFFFFFFF"}),
    [](const testing::TestParamInfo<U64HexCase>& info) {
        // Индекс обеспечивает допустимое и уникальное имя параметризованного теста.
        return "Case" + std::to_string(info.index);
    });

// Проверяем, что шестнадцатеричные цифры A–F записываются в верхнем регистре.
TEST(ConvU64ToHex, ProducesUppercaseDigits) {
    std::array<char, CONV_HEX_STR_MAX> buffer{};
    ASSERT_EQ(10u, conv_u64_to_hex(0xabcdef12ULL, buffer.data(), buffer.size()));
    EXPECT_STREQ("0xABCDEF12", buffer.data());
}

// Проверяем отсутствие ведущих нулей после префикса 0x.
TEST(ConvU64ToHex, DoesNotWriteLeadingZeroes) {
    std::array<char, CONV_HEX_STR_MAX> buffer{};
    ASSERT_EQ(3u, conv_u64_to_hex(0x0AULL, buffer.data(), buffer.size()));
    EXPECT_STREQ("0xA", buffer.data());
}

// При нулевом указателе функция должна вернуть 0, не обращаясь к памяти.
TEST(ConvU64ToHex, NullOutputReturnsZero) {
    EXPECT_EQ(0u, conv_u64_to_hex(123, nullptr, 10));
}

// При размере 0 запрещена запись даже завершающего нулевого символа.
TEST(ConvU64ToHex, ZeroSizeDoesNotModifyBuffer) {
    std::array<char, 8> buffer;
    FillCanary(buffer);

    EXPECT_EQ(0u, conv_u64_to_hex(123, buffer.data(), 0));
    ExpectCanary(buffer, 0, buffer.size());
}

// При нехватке места функция возвращает 0 и очищает только первый байт.
TEST(ConvU64ToHex, InsufficientBufferIsCleared) {
    std::array<char, CONV_HEX_STR_MAX + 4> buffer;
    FillCanary(buffer);

    // Для "0x0" нужны три символа и завершающий нулевой байт.
    EXPECT_EQ(0u, conv_u64_to_hex(0, buffer.data(), 3));
    EXPECT_EQ('\0', buffer[0]);
    ExpectCanary(buffer, 1, buffer.size());
}

// Проверяем успешную запись при минимально достаточном размере буфера.
TEST(ConvU64ToHex, ExactBufferSizeIsSufficient) {
    std::array<char, 4> buffer;
    FillCanary(buffer);

    EXPECT_EQ(3u, conv_u64_to_hex(0, buffer.data(), buffer.size()));
    EXPECT_STREQ("0x0", buffer.data());
}

// UINT64_MAX в HEX занимает 18 символов и один байт под терминатор.
TEST(ConvU64ToHex, MaximumValueRequiresNineteenBytes) {
    std::array<char, 19> buffer;
    FillCanary(buffer);

    EXPECT_EQ(0u, conv_u64_to_hex(
                      std::numeric_limits<std::uint64_t>::max(),
                      buffer.data(), 18));
    EXPECT_EQ('\0', buffer[0]);

    FillCanary(buffer);
    EXPECT_EQ(18u, conv_u64_to_hex(
                       std::numeric_limits<std::uint64_t>::max(),
                       buffer.data(), 19));
    EXPECT_STREQ("0xFFFFFFFFFFFFFFFF", buffer.data());
}

// Перебираем все ненулевые недостаточные размеры буфера для UINT64_MAX.
TEST(ConvU64ToHex, EverySmallBufferSizeFailsSafely) {
    // Физический буфер больше переданного размера: проверяем соблюдение лимита API.
    for (std::size_t size = 1; size < 19; ++size) {
        std::array<char, 24> buffer;
        FillCanary(buffer);

        EXPECT_EQ(0u, conv_u64_to_hex(
                          std::numeric_limits<std::uint64_t>::max(),
                          buffer.data(), size))
            << "size = " << size;
        EXPECT_EQ('\0', buffer[0]) << "size = " << size;
        ExpectCanary(buffer, 1, buffer.size());
    }
}

// Сравниваем результат с snprintf для различных битовых комбинаций.
TEST(ConvU64ToHex, MatchesStandardFormattingForBitPatterns) {
    // Набор включает границы разрядности и характерные битовые комбинации.
    const std::array<std::uint64_t, 12> values = {
        0ULL, 1ULL, 2ULL, 0xAAAAAAAAAAAAAAAAULL,
        0x5555555555555555ULL, 0x8000000000000001ULL,
        0x0101010101010101ULL, 0x1010101010101010ULL,
        0x7FFFFFFFFFFFFFFFULL, 0xF00000000000000FULL,
        0x00000000FFFFFFFFULL,
        std::numeric_limits<std::uint64_t>::max()
    };

    for (const auto value : values) {
        std::array<char, CONV_HEX_STR_MAX> buffer{};
        const std::string expected = ExpectedHex(value);

        const std::size_t length =
            conv_u64_to_hex(value, buffer.data(), buffer.size());

        EXPECT_EQ(expected, buffer.data());
        EXPECT_EQ(expected.size(), length);
    }
}

// -----------------------------------------------------------------------------
// conv_u64_to_dec
// -----------------------------------------------------------------------------

struct U64DecCase {
    std::uint64_t value;
    const char* expected;
};

class ConvU64ToDecTest : public testing::TestWithParam<U64DecCase> {};

// Для каждого параметра проверяем строку, возвращаемую длину, терминатор и защитные байты.
TEST_P(ConvU64ToDecTest, ConvertsValueAndReturnsLengthWithoutNullTerminator) {
    std::array<char, CONV_DEC_STR_MAX + 8> buffer;
    FillCanary(buffer);

    // Каждый набор параметров выполняется как отдельный экземпляр GoogleTest.
    const auto& param = GetParam();
    const std::size_t length =
        conv_u64_to_dec(param.value, buffer.data(), buffer.size());

    // Сравниваем содержимое строки с заранее заданным эталоном.
    EXPECT_STREQ(param.expected, buffer.data());
    // Возвращаемая длина не включает завершающий нулевой символ.
    EXPECT_EQ(std::strlen(param.expected), length);
    EXPECT_EQ('\0', buffer[length]);
    // Байты после терминатора должны остаться неизменными.
    ExpectCanary(buffer, length + 1, buffer.size());
}

// Регистрируем отдельный экземпляр теста для каждой пары входа и ожидаемой строки.
INSTANTIATE_TEST_SUITE_P(
    RepresentativeValues,
    ConvU64ToDecTest,
    testing::Values(
        U64DecCase{0, "0"},
        U64DecCase{1, "1"},
        U64DecCase{9, "9"},
        U64DecCase{10, "10"},
        // Пары 99/100 и 999/1000 проверяют увеличение числа десятичных цифр.
        U64DecCase{99, "99"},
        U64DecCase{100, "100"},
        U64DecCase{999, "999"},
        U64DecCase{1000, "1000"},
        U64DecCase{1234567890ULL, "1234567890"},
        U64DecCase{1000000000000000000ULL, "1000000000000000000"},
        // Максимум uint64_t нельзя корректно представить через знаковый int64_t.
        U64DecCase{18446744073709551615ULL, "18446744073709551615"}),
    [](const testing::TestParamInfo<U64DecCase>& info) {
        // Индекс обеспечивает допустимое и уникальное имя параметризованного теста.
        return "Case" + std::to_string(info.index);
    });

// При нулевом указателе функция должна вернуть 0, не обращаясь к памяти.
TEST(ConvU64ToDec, NullOutputReturnsZero) {
    EXPECT_EQ(0u, conv_u64_to_dec(123, nullptr, 10));
}

// При размере 0 запрещена запись даже завершающего нулевого символа.
TEST(ConvU64ToDec, ZeroSizeDoesNotModifyBuffer) {
    std::array<char, 8> buffer;
    FillCanary(buffer);

    EXPECT_EQ(0u, conv_u64_to_dec(123, buffer.data(), 0));
    ExpectCanary(buffer, 0, buffer.size());
}

// При нехватке места функция возвращает 0 и очищает только первый байт.
TEST(ConvU64ToDec, InsufficientBufferIsCleared) {
    std::array<char, 8> buffer;
    FillCanary(buffer);

    EXPECT_EQ(0u, conv_u64_to_dec(0, buffer.data(), 1));
    EXPECT_EQ('\0', buffer[0]);
    ExpectCanary(buffer, 1, buffer.size());
}

// Проверяем успешную запись при минимально достаточном размере буфера.
TEST(ConvU64ToDec, ExactBufferSizeIsSufficient) {
    std::array<char, 2> buffer;
    FillCanary(buffer);

    EXPECT_EQ(1u, conv_u64_to_dec(0, buffer.data(), buffer.size()));
    EXPECT_STREQ("0", buffer.data());
}

// UINT64_MAX в DEC занимает 20 цифр и один байт под терминатор.
TEST(ConvU64ToDec, MaximumValueRequiresTwentyOneBytes) {
    std::array<char, 21> buffer;
    FillCanary(buffer);

    EXPECT_EQ(0u, conv_u64_to_dec(
                      std::numeric_limits<std::uint64_t>::max(),
                      buffer.data(), 20));
    EXPECT_EQ('\0', buffer[0]);

    FillCanary(buffer);
    EXPECT_EQ(20u, conv_u64_to_dec(
                       std::numeric_limits<std::uint64_t>::max(),
                       buffer.data(), 21));
    EXPECT_STREQ("18446744073709551615", buffer.data());
}

// Перебираем все ненулевые недостаточные размеры буфера для UINT64_MAX.
TEST(ConvU64ToDec, EverySmallBufferSizeFailsSafely) {
    // Физический буфер больше переданного размера: проверяем соблюдение лимита API.
    for (std::size_t size = 1; size < 21; ++size) {
        std::array<char, 24> buffer;
        FillCanary(buffer);

        EXPECT_EQ(0u, conv_u64_to_dec(
                          std::numeric_limits<std::uint64_t>::max(),
                          buffer.data(), size))
            << "size = " << size;
        EXPECT_EQ('\0', buffer[0]) << "size = " << size;
        ExpectCanary(buffer, 1, buffer.size());
    }
}

// Сравниваем преобразование с независимым эталоном std::to_string.
TEST(ConvU64ToDec, MatchesStdToStringForBoundaryValues) {
    // Набор включает границы разрядности и характерные битовые комбинации.
    const std::array<std::uint64_t, 12> values = {
        0ULL, 1ULL, 9ULL, 10ULL, 99ULL, 100ULL,
        999ULL, 1000ULL, 999999999ULL,
        1000000000000000000ULL,
        0x8000000000000000ULL,
        std::numeric_limits<std::uint64_t>::max()
    };

    for (const auto value : values) {
        std::array<char, CONV_DEC_STR_MAX> buffer{};
        const std::string expected = ExpectedUnsignedDecimal(value);

        const std::size_t length =
            conv_u64_to_dec(value, buffer.data(), buffer.size());

        EXPECT_EQ(expected, buffer.data());
        EXPECT_EQ(expected.size(), length);
    }
}

// -----------------------------------------------------------------------------
// conv_i64_to_dec
// -----------------------------------------------------------------------------

struct I64DecCase {
    std::int64_t value;
    const char* expected;
};

class ConvI64ToDecTest : public testing::TestWithParam<I64DecCase> {};

// Для каждого параметра проверяем строку, возвращаемую длину, терминатор и защитные байты.
TEST_P(ConvI64ToDecTest, ConvertsValueAndReturnsLengthWithoutNullTerminator) {
    std::array<char, CONV_DEC_STR_MAX + 8> buffer;
    FillCanary(buffer);

    // Каждый набор параметров выполняется как отдельный экземпляр GoogleTest.
    const auto& param = GetParam();
    const std::size_t length =
        conv_i64_to_dec(param.value, buffer.data(), buffer.size());

    // Сравниваем содержимое строки с заранее заданным эталоном.
    EXPECT_STREQ(param.expected, buffer.data());
    // Возвращаемая длина не включает завершающий нулевой символ.
    EXPECT_EQ(std::strlen(param.expected), length);
    EXPECT_EQ('\0', buffer[length]);
    // Байты после терминатора должны остаться неизменными.
    ExpectCanary(buffer, length + 1, buffer.size());
}

// Регистрируем отдельный экземпляр теста для каждой пары входа и ожидаемой строки.
INSTANTIATE_TEST_SUITE_P(
    RepresentativeValues,
    ConvI64ToDecTest,
    testing::Values(
        I64DecCase{0, "0"},
        I64DecCase{1, "1"},
        I64DecCase{-1, "-1"},
        I64DecCase{9, "9"},
        I64DecCase{-9, "-9"},
        I64DecCase{10, "10"},
        I64DecCase{-10, "-10"},
        I64DecCase{99, "99"},
        I64DecCase{-99, "-99"},
        I64DecCase{100, "100"},
        I64DecCase{-100, "-100"},
        I64DecCase{1234567890LL, "1234567890"},
        I64DecCase{-1234567890LL, "-1234567890"},
        I64DecCase{std::numeric_limits<std::int64_t>::max(),
                   "9223372036854775807"},
        // Модуль INT64_MIN на единицу больше INT64_MAX; обычное отрицание опасно.
        I64DecCase{std::numeric_limits<std::int64_t>::min(),
                   "-9223372036854775808"}),
    [](const testing::TestParamInfo<I64DecCase>& info) {
        // Индекс обеспечивает допустимое и уникальное имя параметризованного теста.
        return "Case" + std::to_string(info.index);
    });

// При нулевом указателе функция должна вернуть 0, не обращаясь к памяти.
TEST(ConvI64ToDec, NullOutputReturnsZero) {
    EXPECT_EQ(0u, conv_i64_to_dec(123, nullptr, 10));
}

// При размере 0 запрещена запись даже завершающего нулевого символа.
TEST(ConvI64ToDec, ZeroSizeDoesNotModifyBuffer) {
    std::array<char, 8> buffer;
    FillCanary(buffer);

    EXPECT_EQ(0u, conv_i64_to_dec(-123, buffer.data(), 0));
    ExpectCanary(buffer, 0, buffer.size());
}

// Положительная единица записывается без знака плюс.
TEST(ConvI64ToDec, PositiveOneNeedsTwoBytes) {
    std::array<char, 2> buffer{};
    EXPECT_EQ(1u, conv_i64_to_dec(1, buffer.data(), buffer.size()));
    EXPECT_STREQ("1", buffer.data());
}

// Для отрицательной единицы нужны знак, цифра и терминатор.
TEST(ConvI64ToDec, NegativeOneNeedsThreeBytes) {
    std::array<char, 3> buffer{};
    // Двух байтов хватает на знак и цифру, но не на терминатор.
    EXPECT_EQ(0u, conv_i64_to_dec(-1, buffer.data(), 2));
    EXPECT_EQ('\0', buffer[0]);

    // Возвращаемая длина включает минус, но исключает NUL.
    EXPECT_EQ(2u, conv_i64_to_dec(-1, buffer.data(), 3));
    EXPECT_STREQ("-1", buffer.data());
}

// Ноль представляется одной цифрой и завершающим нулевым символом.
TEST(ConvI64ToDec, ZeroNeedsTwoBytes) {
    std::array<char, 2> buffer{};
    EXPECT_EQ(1u, conv_i64_to_dec(0, buffer.data(), buffer.size()));
    EXPECT_STREQ("0", buffer.data());
}

// Проверяем минимальное знаковое число: его модуль не помещается в int64_t.
TEST(ConvI64ToDec, Int64MinRequiresTwentyOneBytes) {
    std::array<char, 21> buffer;
    FillCanary(buffer);

    EXPECT_EQ(0u, conv_i64_to_dec(
                      std::numeric_limits<std::int64_t>::min(),
                      buffer.data(), 20));
    EXPECT_EQ('\0', buffer[0]);

    FillCanary(buffer);
    EXPECT_EQ(20u, conv_i64_to_dec(
                       std::numeric_limits<std::int64_t>::min(),
                       buffer.data(), 21));
    EXPECT_STREQ("-9223372036854775808", buffer.data());
}

// Проверяем максимальное знаковое число и границу размера буфера.
TEST(ConvI64ToDec, Int64MaxRequiresTwentyBytes) {
    std::array<char, 20> buffer;
    FillCanary(buffer);

    EXPECT_EQ(0u, conv_i64_to_dec(
                      std::numeric_limits<std::int64_t>::max(),
                      buffer.data(), 19));
    EXPECT_EQ('\0', buffer[0]);

    FillCanary(buffer);
    EXPECT_EQ(19u, conv_i64_to_dec(
                       std::numeric_limits<std::int64_t>::max(),
                       buffer.data(), 20));
    EXPECT_STREQ("9223372036854775807", buffer.data());
}

// Перебираем недостаточные размеры для INT64_MIN, включая место под знак.
TEST(ConvI64ToDec, EverySmallBufferSizeFailsSafelyForInt64Min) {
    // Физический буфер больше переданного размера: проверяем соблюдение лимита API.
    for (std::size_t size = 1; size < 21; ++size) {
        std::array<char, 24> buffer;
        FillCanary(buffer);

        EXPECT_EQ(0u, conv_i64_to_dec(
                          std::numeric_limits<std::int64_t>::min(),
                          buffer.data(), size))
            << "size = " << size;
        EXPECT_EQ('\0', buffer[0]) << "size = " << size;
        ExpectCanary(buffer, 1, buffer.size());
    }
}

// Перебираем недостаточные размеры для INT64_MAX.
TEST(ConvI64ToDec, EverySmallBufferSizeFailsSafelyForInt64Max) {
    // Физический буфер больше переданного размера: проверяем соблюдение лимита API.
    for (std::size_t size = 1; size < 20; ++size) {
        std::array<char, 24> buffer;
        FillCanary(buffer);

        EXPECT_EQ(0u, conv_i64_to_dec(
                          std::numeric_limits<std::int64_t>::max(),
                          buffer.data(), size))
            << "size = " << size;
        EXPECT_EQ('\0', buffer[0]) << "size = " << size;
        ExpectCanary(buffer, 1, buffer.size());
    }
}

// Сравниваем преобразование с независимым эталоном std::to_string.
TEST(ConvI64ToDec, MatchesStdToStringForBoundaryValues) {
    // Сравниваем оба знака на границах десятичных разрядов и минимуме int64_t.
    const std::array<std::int64_t, 14> values = {
        0, 1, -1, 9, -9, 10, -10, 99, -99,
        100, -100, 1234567890LL, -1234567890LL,
        std::numeric_limits<std::int64_t>::min()
    };

    for (const auto value : values) {
        std::array<char, CONV_DEC_STR_MAX> buffer{};
        const std::string expected = ExpectedSignedDecimal(value);

        const std::size_t length =
            conv_i64_to_dec(value, buffer.data(), buffer.size());

        EXPECT_EQ(expected, buffer.data());
        EXPECT_EQ(expected.size(), length);
    }
}

// Проверяем переход между отрицательными числами, нулём и положительными числами.
TEST(ConvI64ToDec, HandlesValuesAroundZero) {
    // Проверяем смену знака и отсутствие представления отрицательного нуля.
    const std::array<std::int64_t, 7> values = {
        -3, -2, -1, 0, 1, 2, 3
    };

    for (const auto value : values) {
        std::array<char, CONV_DEC_STR_MAX> buffer{};
        ASSERT_GT(conv_i64_to_dec(value, buffer.data(), buffer.size()), 0u);
        EXPECT_EQ(std::to_string(value), buffer.data());
    }
}

// -----------------------------------------------------------------------------
// Header constants / common contract
// -----------------------------------------------------------------------------

// Константа размера HEX-буфера должна учитывать префикс и терминатор.
TEST(ConvConstants, HexBufferCanHoldMaximumFormattedValue) {
    EXPECT_GE(CONV_HEX_STR_MAX, 19);
}

// Константа DEC-буфера должна вмещать максимальное число и терминатор.
TEST(ConvConstants, DecimalBufferCanHoldMaximumFormattedValue) {
    EXPECT_GE(CONV_DEC_STR_MAX, 21);
}

}  // namespace
