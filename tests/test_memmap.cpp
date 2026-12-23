/**
 * @file test_memmap.cpp
 * @brief Модульные host-тесты разбора карты памяти Limine (`src/mm/memmap.c`).
 *
 * @details
 * Зачем нужен этот файл:
 *   Проверяет нормализацию типов регионов Limine, подсчёт `usable` / `reclaimable` памяти,
 *   определение максимального физического адреса, защиту от переполнения `uint64_t` и
 *   обработку ошибочных ответов загрузчика.
 *
 * Как устроены тесты:
 *   - Используются **Death Tests** (`MemmapDeathTest`): так как `memmap.c` хранит
 *     статическое состояние и инициализируется однократно, каждый сценарий запускается
 *     в отдельном дочернем процессе с чистым состоянием модуля.
 *   - Глобальные структуры `limine_memmap_request` и `limine_hhdm_request` заполняются
 *     синтетическими записями прямо в памяти теста.
 */

#include <gtest/gtest.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>
#include <vector>

extern "C" {
#include "mm/memmap.h"
#include "limine_reqs.h"
#include "idt/idt.h"
#include <limine.h>
// Вместо реального загрузчика предоставляем только нужные запросы.
volatile struct limine_memmap_request limine_memmap_request = {};
volatile struct limine_hhdm_request limine_hhdm_request = {};
}

namespace {
std::string serial_output;
}
// Заглушка последовательного порта: никаких аппаратных инструкций.
extern "C" void serial_print(const char *s) { serial_output += s; }

namespace {
// Предельное значение используется для проверки насыщения и переполнений.
constexpr uint64_t Max = std::numeric_limits<uint64_t>::max();
// Типичное смещение прямого отображения физической памяти в верхней половине VA.
constexpr uint64_t Hhdm = 0xffff800000000000ULL;

class MemmapDeathTest : public ::testing::Test {
protected:
    // Записи принадлежат fixture; загрузчик передаёт отдельный массив указателей.
    std::vector<limine_memmap_entry> entries;
    std::vector<limine_memmap_entry *> pointers;
    limine_memmap_response response{};
    limine_hhdm_response hhdm{};

    void SetUp() override {
        // Повторный запуск исполняемого файла обеспечивает чистое состояние C-модуля.
        ::testing::FLAGS_gtest_death_test_style = "threadsafe";
        serial_output.clear();
        hhdm.offset = Hhdm;
        limine_memmap_request.response = &response;
        limine_hhdm_request.response = &hhdm;
    }
    // Не оставляем глобальные запросы Limine со ссылками на уничтоженный fixture.
    void TearDown() override {
        limine_memmap_request.response = nullptr;
        limine_hhdm_request.response = nullptr;
    }
    // Формируем массив указателей после заполнения вектора записей.
    void Publish() {
        pointers.clear();
        for (auto &entry : entries) pointers.push_back(&entry);
        response.entry_count = pointers.size();
        response.entries = pointers.data();
    }
    // Добавляем исходную запись загрузчика без предварительной нормализации.
    void Add(uint64_t base, uint64_t length, uint64_t type = LIMINE_MEMMAP_USABLE) {
        limine_memmap_entry e{};
        e.base = base; e.length = length; e.type = type;
        entries.push_back(e);
    }
    // Общий контракт недоступной карты: нет записей, статистики и смещения HHDM.
    void ExpectEmpty() {
        EXPECT_EQ(0u, memmap_get_entry_count());
        EXPECT_EQ(nullptr, memmap_get_entry(0));
        EXPECT_EQ(0u, memmap_get_total_usable());
        EXPECT_EQ(0u, memmap_get_total_reclaimable());
        EXPECT_EQ(0u, memmap_get_highest_address());
        EXPECT_EQ(0u, memmap_get_hhdm_offset());
    }
};

// ASSERT_EXIT проверяет код завершения дочернего процесса.
// ASSERT_* внутри lambda завершает только lambda, поэтому проверяем
// HasFailure() после её возврата. EXPECT_* также учитываются.
// _Exit исключает повторное выполнение инфраструктуры GoogleTest в ребёнке.
template <typename Scenario>
[[noreturn]] void RunIsolated(Scenario scenario) {
    scenario();
    const bool failed = ::testing::Test::HasFailure();
    if (failed) {
        // Переносим диагностику дочернего процесса в stderr для разбора ошибки CI.
        const auto *info = ::testing::UnitTest::GetInstance()->current_test_info();
        if (info != nullptr) {
            const auto *result = info->result();
            for (int i = 0; i < result->total_part_count(); ++i) {
                const auto &part = result->GetTestPartResult(i);
                if (part.failed()) {
                    std::fprintf(stderr, "%s:%d: %s\n",
                                 part.file_name() ? part.file_name() : "?",
                                 part.line_number(), part.message());
                }
            }
        }
    }
    // Перед _Exit явно сбрасываем буферы вывода, поскольку деструкторы не вызываются.
    std::fflush(nullptr);
    std::_Exit(failed ? EXIT_FAILURE : EXIT_SUCCESS);
}

// До инициализации данные недоступны, выходной адрес не изменяется.
TEST_F(MemmapDeathTest, InitialState) {
    ASSERT_EXIT((RunIsolated([&] {
        EXPECT_EQ(MEMMAP_NOT_INITIALIZED, memmap_get_status());
        ExpectEmpty();
        uint64_t out = 42;
        EXPECT_FALSE(memmap_find_free_region(1, 1, &out));
        EXPECT_EQ(42u, out);
        EXPECT_EQ(0u, memmap_for_each_type(MEMMAP_ENTRY_USABLE, nullptr, nullptr));
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

// Проверяем каждый ошибочный статус и сохранение ошибки при повторном вызове.
TEST_F(MemmapDeathTest, MissingResponse) {
    ASSERT_EXIT((RunIsolated([&] {
        limine_memmap_request.response = nullptr;
        EXPECT_EQ(MEMMAP_ERR_NO_RESPONSE, memmap_init());
        ExpectEmpty();
        // Восстанавливаем или формируем ответ загрузчика с одной доступной страницей.
        Add(0, 4096); Publish();
        limine_memmap_request.response = &response;
        EXPECT_EQ(MEMMAP_ERR_NO_RESPONSE, memmap_init());
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}
// Ответ существует, но не содержит ни одной записи.
TEST_F(MemmapDeathTest, EmptyResponse) {
    ASSERT_EXIT((RunIsolated([&] {
        EXPECT_EQ(MEMMAP_ERR_EMPTY, memmap_init()); ExpectEmpty();
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}
// Ненулевое число записей без массива указателей является некорректным ответом.
TEST_F(MemmapDeathTest, MissingEntries) {
    ASSERT_EXIT((RunIsolated([&] {
        response.entry_count = 1;
        EXPECT_EQ(MEMMAP_ERR_INVALID_ENTRIES, memmap_init()); ExpectEmpty();
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}
// Корректной карты недостаточно, если загрузчик не сообщил смещение HHDM.
TEST_F(MemmapDeathTest, MissingHhdm) {
    ASSERT_EXIT((RunIsolated([&] {
        // Восстанавливаем или формируем ответ загрузчика с одной доступной страницей.
        Add(0, 4096); Publish(); limine_hhdm_request.response = nullptr;
        EXPECT_EQ(MEMMAP_ERR_NO_HHDM, memmap_init()); ExpectEmpty();
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}
// Массив указателей существует, но ни одна запись недоступна.
TEST_F(MemmapDeathTest, AllEntriesNull) {
    ASSERT_EXIT((RunIsolated([&] {
        // Восстанавливаем или формируем ответ загрузчика с одной доступной страницей.
        Add(0, 4096); Publish(); pointers[0] = nullptr;
        EXPECT_EQ(MEMMAP_ERR_INVALID_ENTRIES, memmap_init()); ExpectEmpty();
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

// Все известные типы Limine и неизвестное значение.
TEST_F(MemmapDeathTest, MapsAllTypes) {
    ASSERT_EXIT((RunIsolated([&] {
        const uint64_t types[] = {LIMINE_MEMMAP_USABLE, LIMINE_MEMMAP_RESERVED,
            LIMINE_MEMMAP_ACPI_RECLAIMABLE, LIMINE_MEMMAP_ACPI_NVS,
            LIMINE_MEMMAP_BAD_MEMORY, LIMINE_MEMMAP_BOOTLOADER_RECLAIMABLE,
            LIMINE_MEMMAP_KERNEL_AND_MODULES, LIMINE_MEMMAP_FRAMEBUFFER, Max};
        // Эталон соответствует порядку входных типов, включая неизвестный тип.
        const memmap_entry_type_t expected[] = {MEMMAP_ENTRY_USABLE, MEMMAP_ENTRY_RESERVED,
            MEMMAP_ENTRY_ACPI_RECLAIMABLE, MEMMAP_ENTRY_ACPI_NVS, MEMMAP_ENTRY_BAD_MEMORY,
            MEMMAP_ENTRY_BOOTLOADER_RECLAIMABLE, MEMMAP_ENTRY_KERNEL_AND_MODULES,
            MEMMAP_ENTRY_FRAMEBUFFER, MEMMAP_ENTRY_UNKNOWN};
        for (size_t i = 0; i < 9; ++i) Add(i * 4096, 4096, types[i]);
        Publish(); ASSERT_EQ(MEMMAP_OK, memmap_init());
        ASSERT_EQ(9u, memmap_get_entry_count());
        for (size_t i = 0; i < 9; ++i) {
            SCOPED_TRACE(i);
            const auto *e = memmap_get_entry(i); ASSERT_NE(nullptr, e);
            EXPECT_EQ(expected[i], e->type); EXPECT_EQ(i * 4096, e->base);
            EXPECT_EQ(4096u, e->length);
        }
        EXPECT_EQ(4096u, memmap_get_total_usable());
        // В reclaimable входят две области: ACPI и память загрузчика.
        EXPECT_EQ(8192u, memmap_get_total_reclaimable());
        // Верхняя граница карты — конец последней области, а не адрес её последнего байта.
        EXPECT_EQ(9u * 4096, memmap_get_highest_address());
        EXPECT_EQ(Hhdm, memmap_get_hhdm_offset());
        EXPECT_EQ(nullptr, memmap_get_entry(9));
        EXPECT_EQ(nullptr, memmap_get_entry(SIZE_MAX));
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

// Пропускаем NULL, сохраняем порядок и независимую копию записей.
TEST_F(MemmapDeathTest, CopiesEntriesAndSkipsNull) {
    ASSERT_EXIT((RunIsolated([&] {
        Add(9000, 100); Add(100, 50); Add(200, 30); Publish(); pointers[1] = nullptr;
        ASSERT_EQ(MEMMAP_OK, memmap_init()); ASSERT_EQ(2u, memmap_get_entry_count());
        // Изменяем данные загрузчика после init, чтобы проверить независимость копии.
        entries[0].base = 1; entries[2].length = 1;
        limine_memmap_request.response = nullptr;
        EXPECT_EQ(MEMMAP_OK, memmap_init());
        ASSERT_NE(nullptr, memmap_get_entry(0)); ASSERT_NE(nullptr, memmap_get_entry(1));
        EXPECT_EQ(9000u, memmap_get_entry(0)->base);
        EXPECT_EQ(30u, memmap_get_entry(1)->length);
        EXPECT_EQ(130u, memmap_get_total_usable());
        EXPECT_EQ(9100u, memmap_get_highest_address());
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

// Статический буфер ограничен, но статистика учитывает всю карту.
TEST_F(MemmapDeathTest, CapacityLimit) {
    ASSERT_EXIT((RunIsolated([&] {
        for (size_t i = 0; i < MEMMAP_MAX_ENTRIES + 2; ++i) Add(i * 4096, 4096);
        Publish(); ASSERT_EQ(MEMMAP_OK, memmap_init());
        EXPECT_EQ(MEMMAP_MAX_ENTRIES, memmap_get_entry_count());
        EXPECT_EQ(nullptr, memmap_get_entry(MEMMAP_MAX_ENTRIES));
        // Статистика должна включать даже записи, не поместившиеся во внутренний буфер.
        EXPECT_EQ((MEMMAP_MAX_ENTRIES + 2ULL) * 4096, memmap_get_total_usable());
        EXPECT_EQ(memmap_get_total_usable(), memmap_get_highest_address());
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

// Суммы и верхняя граница насыщаются при переполнении uint64_t.
TEST_F(MemmapDeathTest, SaturatingArithmetic) {
    ASSERT_EXIT((RunIsolated([&] {
        // Первая запись переполняет base + length, вторая — сумму доступной памяти.
        Add(1, Max); Add(0, 10);
        // Два разных reclaimable-типа вместе также превышают предел uint64_t.
        Add(0, Max, LIMINE_MEMMAP_ACPI_RECLAIMABLE);
        Add(0, 1, LIMINE_MEMMAP_BOOTLOADER_RECLAIMABLE);
        Publish(); ASSERT_EQ(MEMMAP_OK, memmap_init());
        EXPECT_EQ(Max, memmap_get_total_usable());
        EXPECT_EQ(Max, memmap_get_total_reclaimable());
        EXPECT_EQ(Max, memmap_get_highest_address());
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

// Callback получает только подходящие записи, в исходном порядке.
struct Visit { std::vector<uint64_t> bases; size_t limit; };
bool Collect(const memmap_entry_t *e, void *ctx) {
    auto &v = *static_cast<Visit *>(ctx);
    // Сначала учитываем текущую запись, затем решаем, продолжать ли обход.
    v.bases.push_back(e->base); return v.bases.size() < v.limit;
}
TEST_F(MemmapDeathTest, IterationAndEarlyStop) {
    ASSERT_EXIT((RunIsolated([&] {
        Add(100, 10); Add(200, 10, LIMINE_MEMMAP_RESERVED); Add(300, 10);
        Publish(); ASSERT_EQ(MEMMAP_OK, memmap_init());
        // Один callback обходит все совпадения, другой останавливается после первого.
        Visit all{{}, 10}; Visit first{{}, 1};
        EXPECT_EQ(2u, memmap_for_each_type(MEMMAP_ENTRY_USABLE, Collect, &all));
        EXPECT_EQ((std::vector<uint64_t>{100, 300}), all.bases);
        EXPECT_EQ(1u, memmap_for_each_type(MEMMAP_ENTRY_USABLE, Collect, &first));
        EXPECT_EQ((std::vector<uint64_t>{100}), first.bases);
        EXPECT_EQ(0u, memmap_for_each_type(MEMMAP_ENTRY_UNKNOWN, Collect, &all));
        EXPECT_EQ(0u, memmap_for_each_type(MEMMAP_ENTRY_USABLE, nullptr, nullptr));
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

// Поиск выбирает первую подходящую запись, а не минимальный адрес.
TEST_F(MemmapDeathTest, FirstFitAndAlignment) {
    ASSERT_EXIT((RunIsolated([&] {
        Add(0, 0x10000, LIMINE_MEMMAP_RESERVED);
        // Первая usable-область начинается не на границе страницы.
        Add(0x8001, 0x1fff); Add(0x1000, 0x4000);
        Publish(); ASSERT_EQ(MEMMAP_OK, memmap_init());
        uint64_t out = 0;
        // После округления 0x8001 до 0x9000 остаётся ровно одна страница.
        EXPECT_TRUE(memmap_find_free_region(0x1000, 0x1000, &out)); EXPECT_EQ(0x9000u, out);
        // Запрос на байт больше вынуждает перейти к следующей usable-области.
        EXPECT_TRUE(memmap_find_free_region(0x1001, 0x1000, &out)); EXPECT_EQ(0x1000u, out);
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

// Некорректные параметры и отсутствие подходящей области не меняют out.
TEST_F(MemmapDeathTest, InvalidSearch) {
    ASSERT_EXIT((RunIsolated([&] {
        Add(0x1000, 0x1000); Publish(); ASSERT_EQ(MEMMAP_OK, memmap_init());
        uint64_t out = 42;
        // Проверяем нулевой размер, недопустимое выравнивание и отсутствие результата.
        EXPECT_FALSE(memmap_find_free_region(0, 1, &out));
        EXPECT_FALSE(memmap_find_free_region(1, 0, &out));
        EXPECT_FALSE(memmap_find_free_region(1, 3, &out));
        EXPECT_FALSE(memmap_find_free_region(1, 1, nullptr));
        EXPECT_FALSE(memmap_find_free_region(0x1001, 1, &out));
        EXPECT_EQ(42u, out);
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

// Переполнение конца региона и округления адреса исключает запись из поиска.
TEST_F(MemmapDeathTest, SearchSkipsOverflowAndZeroLength) {
    ASSERT_EXIT((RunIsolated([&] {
        // Первые две записи опасны переполнением, третья имеет нулевую длину.
        Add(Max - 5, 10); Add(Max - 2, 1); Add(0, 0); Add(0x2000, 4096);
        Publish(); ASSERT_EQ(MEMMAP_OK, memmap_init());
        uint64_t out = 0;
        EXPECT_TRUE(memmap_find_free_region(1, 4096, &out)); EXPECT_EQ(0x2000u, out);
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

// Нулевой физический адрес является допустимым результатом поиска.
TEST_F(MemmapDeathTest, ZeroPhysicalAddress) {
    ASSERT_EXIT((RunIsolated([&] {
        // Восстанавливаем или формируем ответ загрузчика с одной доступной страницей.
        Add(0, 4096); Publish(); ASSERT_EQ(MEMMAP_OK, memmap_init());
        uint64_t out = 42;
        EXPECT_TRUE(memmap_find_free_region(4096, 4096, &out)); EXPECT_EQ(0u, out);
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

// Сводка проверяется через заглушку serial_print и настоящую conv.c.
TEST_F(MemmapDeathTest, SummarySuccess) {
    ASSERT_EXIT((RunIsolated([&] {
        Add(0x1000, 0x2000); Publish(); ASSERT_EQ(MEMMAP_OK, memmap_init());
        memmap_print_summary();
        EXPECT_EQ("[OK] MEMMAP: entries=1, usable=0x2000, highest=0x3000, hhdm=0xFFFF800000000000\n", serial_output);
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}
// При ошибке инициализации сводка сообщает статус вместо статистики карты.
TEST_F(MemmapDeathTest, SummaryError) {
    ASSERT_EXIT((RunIsolated([&] {
        limine_memmap_request.response = nullptr;
        ASSERT_EQ(MEMMAP_ERR_NO_RESPONSE, memmap_init());
        memmap_print_summary();
        EXPECT_EQ("[WARN] MEMMAP: unavailable (status=" + std::to_string(MEMMAP_ERR_NO_RESPONSE) + ")\n", serial_output);
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}
} // namespace
