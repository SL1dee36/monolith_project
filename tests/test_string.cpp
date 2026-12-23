/**
 * @file test_string.cpp
 * @brief Модульные host-тесты ядерных строковых и memory-функций (`src/lib/string.c`).
 *
 * @details
 * Зачем нужен этот файл:
 *   Проверяет `kstrlen`, `kstrcmp`, `kstrncmp`, `kmemset`, `kmemcpy`, `kmemmove` и `kmemcmp`,
 *   включая параметризованные тесты (GoogleTest `TestWithParam`), обработку `NULL`,
 *   нулевых длин, перекрывающихся областей в `kmemmove` и символов `>= 0x80`.
 *   Как и в `test_conv.cpp`, используется сторожевой байт `kCanary = 0x7E` для контроля
 *   неприкосновенности соседних байтов буфера.
 */

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>

// Реализация компилируется как C, тесты — как C++.
extern "C" {
#include "lib/string.h"
}

namespace {

// Для функций сравнения важен знак результата, а не его величина.
int Sign(int value) { return (value > 0) - (value < 0); }

// Сторожевой байт отличает нетронутые участки буфера от записанных данных.
constexpr std::uint8_t kCanary = 0x7E;

// kstrlen -------------------------------------------------------------------

struct LengthCase { const char* text; std::size_t length; };
class KstrlenTest : public testing::TestWithParam<LengthCase> {};

// Длина не включает завершающий нулевой байт.
TEST_P(KstrlenTest, ReturnsLength) {
    EXPECT_EQ(GetParam().length, kstrlen(GetParam().text));
}

// Включаем встроенный NUL, старшие байты и расширенный контракт для nullptr.
INSTANTIATE_TEST_SUITE_P(Inputs, KstrlenTest, testing::Values(
    LengthCase{"", 0}, LengthCase{"monolith", 8}, LengthCase{"a", 1},
    LengthCase{"a\0b", 1}, LengthCase{"\0abc", 0},
    LengthCase{" \t\n", 3}, LengthCase{"\x80\xFF", 2},
    LengthCase{nullptr, 0}));

// Проверяем длинную строку и отсутствие изменений исходных данных.
TEST(Kstrlen, LongString) {
    std::string text(4096, 'x');
    // Копия позволяет проверить, что вычисление длины не изменяет строку.
    const auto original = text;
    EXPECT_EQ(std::strlen(text.c_str()), kstrlen(text.c_str()));
    EXPECT_EQ(original, text);
}

// Указатель может указывать на середину строки.
TEST(Kstrlen, InteriorPointer) {
    const char text[] = "abcdef";
    EXPECT_EQ(4u, kstrlen(text + 2));
    EXPECT_EQ(0u, kstrlen(text + 6));
}

// kstrcmp -------------------------------------------------------------------

struct CompareCase { const char* a; const char* b; int sign; };
class KstrcmpTest : public testing::TestWithParam<CompareCase> {};

// Проверяем порядок строк и симметрию знака при перестановке аргументов.
TEST_P(KstrcmpTest, LexicographicOrder) {
    const auto p = GetParam();
    EXPECT_EQ(p.sign, Sign(kstrcmp(p.a, p.b)));
    EXPECT_EQ(-p.sign, Sign(kstrcmp(p.b, p.a)));
    // Стандартная strcmp не принимает NULL.
    if (p.a && p.b) {
        EXPECT_EQ(Sign(std::strcmp(p.a, p.b)), Sign(kstrcmp(p.a, p.b)));
    }
}

// Старшие байты выявляют ошибочное сравнение через знаковый char.
INSTANTIATE_TEST_SUITE_P(Inputs, KstrcmpTest, testing::Values(
    CompareCase{"", "", 0}, CompareCase{"abc", "abc", 0},
    CompareCase{"abc", "abd", -1}, CompareCase{"ab", "abc", -1},
    CompareCase{"", "a", -1}, CompareCase{"A", "a", -1},
    CompareCase{"\x80", "\x7F", 1}, CompareCase{"\xFF", "\x80", 1},
    CompareCase{"a\0x", "a\0y", 0}, CompareCase{"az", "ba", -1},
    CompareCase{nullptr, nullptr, 0}, CompareCase{nullptr, "a", -1},
    CompareCase{nullptr, "", -1}));

// Одинаковые указатели и различие в конце длинной строки.
TEST(Kstrcmp, SamePointerAndLongPrefix) {
    std::string a(4096, 'a');
    auto b = a;
    // Различие находится в последнем символе после длинного общего префикса.
    b.back() = 'b';
    EXPECT_EQ(0, kstrcmp(a.c_str(), a.c_str()));
    EXPECT_LT(kstrcmp(a.c_str(), b.c_str()), 0);
}

// kstrncmp ------------------------------------------------------------------

struct BoundedCase { const char* a; const char* b; std::size_t n; int sign; };
class KstrncmpTest : public testing::TestWithParam<BoundedCase> {};

// Различие после n байт не влияет на результат.
TEST_P(KstrncmpTest, BoundedOrder) {
    const auto p = GetParam();
    EXPECT_EQ(p.sign, Sign(kstrncmp(p.a, p.b, p.n)));
    EXPECT_EQ(-p.sign, Sign(kstrncmp(p.b, p.a, p.n)));
    if (p.a && p.b) {
        EXPECT_EQ(Sign(std::strncmp(p.a, p.b, p.n)),
                  Sign(kstrncmp(p.a, p.b, p.n)));
    }
}

// Проверяем границу n, ранний NUL и приоритет нулевой длины над nullptr.
INSTANTIATE_TEST_SUITE_P(Inputs, KstrncmpTest, testing::Values(
    BoundedCase{"abcdef", "abcxyz", 3, 0},
    BoundedCase{"abcdef", "abcxyz", 4, -1},
    BoundedCase{"a", "b", 0, 0}, BoundedCase{"ab", "abc", 5, -1},
    BoundedCase{"ab", "ab", 100, 0}, BoundedCase{"", "a", 1, -1},
    BoundedCase{"\x80", "\x7F", 1, 1}, BoundedCase{"a\0x", "a\0y", 3, 0},
    BoundedCase{nullptr, "a", 2, -1}, BoundedCase{nullptr, nullptr, 2, 0},
    BoundedCase{nullptr, "a", 0, 0}, BoundedCase{nullptr, nullptr, 0, 0}));

// Ровно n доступных байт без '\0': чтение следующего байта недопустимо.
TEST(Kstrncmp, NonTerminatedArrays) {
    // Массивы намеренно не содержат терминатора; ASan может выявить лишнее чтение.
    const char a[] = {'a', 'b', 'c'};
    const char b[] = {'a', 'b', 'c'};
    const char c[] = {'a', 'b', 'd'};
    EXPECT_EQ(0, kstrncmp(a, b, sizeof(a)));
    EXPECT_EQ(0, kstrncmp(a, c, 2));
    EXPECT_LT(kstrncmp(a, c, sizeof(a)), 0);
    EXPECT_EQ(0, kstrncmp(a, a, sizeof(a)));
}

// Даже очень большое n не отменяет остановку на нулевом байте.
TEST(Kstrncmp, StopsAtTerminator) {
    const char a[] = "ab";
    const char b[] = "ab";
    EXPECT_EQ(0, kstrncmp(a, b, std::numeric_limits<std::size_t>::max()));
}

// kmemset -------------------------------------------------------------------

class KmemsetTest : public testing::TestWithParam<int> {};

// Проверяем преобразование int в байт, возвращаемый указатель и обе границы.
TEST_P(KmemsetTest, MatchesStandardAndPreservesGuards) {
    std::array<std::uint8_t, 16> actual;
    actual.fill(kCanary);
    auto expected = actual;
    // Эталон меняет только внутренние восемь байтов, оставляя защитные края.
    std::memset(expected.data() + 3, GetParam(), 8);
    EXPECT_EQ(static_cast<void*>(actual.data() + 3),
              kmemset(actual.data() + 3, GetParam(), 8));
    EXPECT_EQ(expected, actual);
}

// Значения вне диапазона байта проверяют преобразование к unsigned char.
INSTANTIATE_TEST_SUITE_P(ByteValues, KmemsetTest,
    testing::Values(0, 1, 0xAA, 0xFF, 0x100, 0x1AB, -1, -128));

// Проверяем все длины, включая нулевую и полный размер буфера.
TEST(Kmemset, AllLengths) {
    for (std::size_t n = 0; n <= 32; ++n) {
        // При ошибке GoogleTest укажет конкретную проверяемую длину.
        SCOPED_TRACE(n);
        std::array<std::uint8_t, 32> actual;
        actual.fill(kCanary);
        auto expected = actual;
        std::memset(expected.data(), 0xAA, n);
        EXPECT_EQ(static_cast<void*>(actual.data()), kmemset(actual.data(), 0xAA, n));
        EXPECT_EQ(expected, actual);
    }
}

// NULL обрабатывается согласно реализации библиотеки, без записи в память.
TEST(Kmemset, NullDestination) {
    EXPECT_EQ(nullptr, kmemset(nullptr, 0x11, 4));
    EXPECT_EQ(nullptr, kmemset(nullptr, 0, 0));
}

// kmemcpy -------------------------------------------------------------------

// Копирование бинарных данных, в том числе нулевых и старших байтов.
TEST(Kmemcpy, BinaryDataAndGuards) {
    std::array<std::uint8_t, 8> src{0, 10, 20, 30, 40, 50, 0x80, 0xFF};
    const auto original = src;
    std::array<std::uint8_t, 16> dst;
    dst.fill(kCanary);
    auto expected = dst;
    // Сравниваем весь буфер, включая байты до и после целевого диапазона.
    std::memcpy(expected.data() + 3, src.data(), src.size());
    EXPECT_EQ(static_cast<void*>(dst.data() + 3),
              kmemcpy(dst.data() + 3, src.data(), src.size()));
    EXPECT_EQ(expected, dst);
    EXPECT_EQ(original, src);
}

// Все размеры копирования, включая ноль, с проверкой всего буфера.
TEST(Kmemcpy, AllLengths) {
    std::array<std::uint8_t, 64> src{};
    // Различные значения позволяют заметить перестановку или пропуск байтов.
    for (std::size_t i = 0; i < src.size(); ++i) src[i] = static_cast<std::uint8_t>(i);
    const auto original = src;
    for (std::size_t n = 0; n <= src.size(); ++n) {
        // При ошибке GoogleTest укажет конкретную проверяемую длину.
        SCOPED_TRACE(n);
        std::array<std::uint8_t, 66> dst;
        dst.fill(kCanary);
        auto expected = dst;
        std::memcpy(expected.data() + 1, src.data(), n);
        EXPECT_EQ(static_cast<void*>(dst.data() + 1), kmemcpy(dst.data() + 1, src.data(), n));
        EXPECT_EQ(expected, dst);
        EXPECT_EQ(original, src);
    }
}

// При NULL в любом аргументе возвращается dest; буфер не меняется.
TEST(Kmemcpy, NullArguments) {
    std::array<std::uint8_t, 4> dst{1, 2, 3, 4};
    const auto original = dst;
    // Контракт ядра для nullptr проверяем отдельно от стандартной memcpy.
    EXPECT_EQ(nullptr, kmemcpy(nullptr, dst.data(), 4));
    EXPECT_EQ(static_cast<void*>(dst.data()), kmemcpy(dst.data(), nullptr, 4));
    EXPECT_EQ(nullptr, kmemcpy(nullptr, nullptr, 4));
    EXPECT_EQ(nullptr, kmemcpy(nullptr, nullptr, 0));
    EXPECT_EQ(original, dst);
}

// kmemmove ------------------------------------------------------------------

// Сдвиг влево с копированием завершающего нулевого байта.
TEST(Kmemmove, OverlapLeft) {
    char buf[10] = "abcdef";
    // Пятый копируемый байт — NUL, поэтому результат становится строкой cdef.
    EXPECT_EQ(static_cast<void*>(buf), kmemmove(buf, buf + 2, 5));
    EXPECT_STREQ("cdef", buf);
}

// Сдвиг вправо не должен уничтожать ещё не прочитанные байты.
TEST(Kmemmove, OverlapRight) {
    char buf[10] = "abcdef";
    // Перекрытие требует сохранения исходных байтов до их перезаписи.
    EXPECT_EQ(static_cast<void*>(buf + 2), kmemmove(buf + 2, buf, 4));
    EXPECT_STREQ("ababcd", buf);
}

// Исчерпываем все допустимые смещения и длины внутри небольшого массива.
// Сравнение всего массива выявляет запись за пределами целевой области.
TEST(Kmemmove, AllOffsetsAndLengths) {
    constexpr std::size_t size = 12;
    for (std::size_t src = 0; src < size; ++src) {
        for (std::size_t dst = 0; dst < size; ++dst) {
            // Ограничиваем длину остатком обеих областей, чтобы сам тест был корректен.
            for (std::size_t n = 0; n <= size - src && n <= size - dst; ++n) {
                SCOPED_TRACE(testing::Message() << "src=" << src << " dst=" << dst << " n=" << n);
                std::array<std::uint8_t, size + 2> actual{};
                // По одному защитному байту с каждой стороны рабочей области.
                actual.front() = actual.back() = kCanary;
                for (std::size_t i = 0; i < size; ++i) actual[i + 1] = static_cast<std::uint8_t>(i * 23);
                auto expected = actual;
                // Стандартная memmove служит эталоном и для перекрывающихся областей.
                std::memmove(expected.data() + 1 + dst, expected.data() + 1 + src, n);
                EXPECT_EQ(static_cast<void*>(actual.data() + 1 + dst),
                          kmemmove(actual.data() + 1 + dst, actual.data() + 1 + src, n));
                EXPECT_EQ(expected, actual);
            }
        }
    }
}

// Непересекающиеся отдельные буферы также должны поддерживаться.
TEST(Kmemmove, SeparateBuffers) {
    const std::array<std::uint8_t, 4> src{0, 1, 0x80, 0xFF};
    std::array<std::uint8_t, 4> dst{};
    EXPECT_EQ(static_cast<void*>(dst.data()), kmemmove(dst.data(), src.data(), src.size()));
    EXPECT_EQ(src, dst);
}

// Самокопирование, нулевая длина и NULL не изменяют содержимое.
TEST(Kmemmove, NoOpAndNullArguments) {
    std::array<std::uint8_t, 4> buf{1, 2, 3, 4};
    const auto original = buf;
    EXPECT_EQ(static_cast<void*>(buf.data()), kmemmove(buf.data(), buf.data(), 4));
    EXPECT_EQ(static_cast<void*>(buf.data() + 1), kmemmove(buf.data() + 1, buf.data(), 0));
    EXPECT_EQ(nullptr, kmemmove(nullptr, buf.data(), 4));
    EXPECT_EQ(static_cast<void*>(buf.data()), kmemmove(buf.data(), nullptr, 4));
    EXPECT_EQ(nullptr, kmemmove(nullptr, nullptr, 4));
    EXPECT_EQ(nullptr, kmemmove(nullptr, nullptr, 0));
    EXPECT_EQ(original, buf);
}

// kmemcmp -------------------------------------------------------------------

// Нулевые байты не завершают сравнение памяти, в отличие от строк.
TEST(Kmemcmp, BinaryData) {
    const std::uint8_t a[] = {1, 0, 3, 4};
    const std::uint8_t b[] = {1, 0, 3, 4};
    const std::uint8_t c[] = {1, 0, 4, 4};
    EXPECT_EQ(0, kmemcmp(a, b, 4));
    EXPECT_EQ(0, kmemcmp(a, a, 4));
    EXPECT_LT(kmemcmp(a, c, 4), 0);
    EXPECT_GT(kmemcmp(c, a, 4), 0);
    // Различие в третьем байте не входит в первые два сравниваемых байта.
    EXPECT_EQ(0, kmemcmp(a, c, 2));
    EXPECT_EQ(0, kmemcmp(a, c, 0));
}

// Все 256 x 256 комбинаций байтов проверяют беззнаковый порядок.
TEST(Kmemcmp, AllBytePairs) {
    for (unsigned i = 0; i < 256; ++i) {
        for (unsigned j = 0; j < 256; ++j) {
            const auto a = static_cast<std::uint8_t>(i);
            const auto b = static_cast<std::uint8_t>(j);
            EXPECT_EQ(Sign(std::memcmp(&a, &b, 1)), Sign(kmemcmp(&a, &b, 1)))
                << "a=" << i << " b=" << j;
        }
    }
}

// Первое различие определяет знак; проверяем каждую позицию и длину.
TEST(Kmemcmp, FirstDifferenceAndAllLengths) {
    std::array<std::uint8_t, 32> a{};
    a.fill(0x80);
    for (std::size_t pos = 0; pos < a.size(); ++pos) {
        auto b = a;
        // Первое различие задаёт порядок; следующее намеренно имеет обратный знак.
        b[pos] = 0x81;
        if (pos + 1 < b.size()) b[pos + 1] = 0;
        // До включения позиции pos в диапазон массивы должны считаться равными.
        for (std::size_t n = 0; n <= a.size(); ++n) {
            SCOPED_TRACE(testing::Message() << "pos=" << pos << " n=" << n);
            EXPECT_EQ(Sign(std::memcmp(a.data(), b.data(), n)), Sign(kmemcmp(a.data(), b.data(), n)));
            EXPECT_EQ(Sign(std::memcmp(b.data(), a.data(), n)), Sign(kmemcmp(b.data(), a.data(), n)));
        }
    }
}

// При n == 0 результат равен нулю даже для NULL; иначе NULL меньше адреса.
TEST(Kmemcmp, NullArguments) {
    const std::uint8_t a[] = {1, 2, 3};
    EXPECT_EQ(0, kmemcmp(nullptr, nullptr, 3));
    EXPECT_LT(kmemcmp(nullptr, a, 3), 0);
    EXPECT_GT(kmemcmp(a, nullptr, 3), 0);
    EXPECT_EQ(0, kmemcmp(nullptr, a, 0));
    EXPECT_EQ(0, kmemcmp(a, nullptr, 0));
    EXPECT_EQ(0, kmemcmp(nullptr, nullptr, 0));
}

} // namespace
// main предоставляется библиотекой gtest_main.
