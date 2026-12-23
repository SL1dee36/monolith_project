/**
 * @file test_pmm.cpp
 * @brief Модульные host-тесты физического менеджера памяти PMM (`src/mm/pmm.c`).
 *
 * @details
 * Зачем нужен этот файл:
 *   Проверяет размещение битовой карты в `USABLE`-регионе, корректную разметку «дыр» и
 *   пересекающихся областей карты памяти, выделение и освобождение 4 KiB фреймов,
 *   защиту нулевого фрейма и самого bitmap, а также защиту от двойного освобождения.
 *
 * Как устроены моки (заглушки):
 *   - Буфер `memory[4 * 4096]` имитирует физическую память через HHDM.
 *   - Функции `memmap_get_status`, `memmap_get_entry`, `memmap_get_hhdm_offset` и др.
 *     подменяются, позволяя конструировать произвольные карты памяти с дырами и ошибками.
 */

#include <gtest/gtest.h>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>
#include <vector>

extern "C" {
#include "mm/pmm.h"
#include "mm/memmap.h"
#include "idt/idt.h"
}

namespace {
// Размер фрейма берётся из API PMM, чтобы не дублировать константу ядра.
constexpr uint64_t Page = PMM_PAGE_SIZE;
constexpr uint64_t Max = std::numeric_limits<uint64_t>::max();
// Буфер имитирует прямое отображение физической памяти через HHDM.
alignas(4096) std::array<uint8_t, 4 * Page> memory{};
// Управляемая карта памяти позволяет моделировать дыры и пересечения областей.
std::vector<memmap_entry_t> entries;
memmap_status_t status;
// Верхняя граница физической памяти задаётся независимо от списка областей.
uint64_t highest;
// Смещение HHDM преобразует физический адрес bitmap в адрес host-буфера.
uint64_t offset;
std::string output;
}

// Заглушки публичного API memmap: не требуют Limine или аппаратных инструкций.
extern "C" {
memmap_status_t memmap_get_status(void) {
    return status;
}
size_t memmap_get_entry_count(void) {
    return entries.size();
}
const memmap_entry_t *memmap_get_entry(size_t index) {
    return index < entries.size() ? &entries[index] : nullptr;
}
uint64_t memmap_get_highest_address(void) {
    return highest;
}
uint64_t memmap_get_hhdm_offset(void) {
    return offset;
}
size_t memmap_for_each_type(memmap_entry_type_t type, memmap_iter_cb_t cb, void *ctx) {
    // Обход доступен только для готовой карты и действительного callback.
    if (status != MEMMAP_OK || cb == nullptr) {
        return 0;
    }
    size_t count = 0;
    for (const auto &entry : entries) {
        if (entry.type == type) {
            // Запись учитывается даже тогда, когда callback требует остановить обход.
            ++count;
            if (!cb(&entry, ctx)) {
                break;
            }
        }
    }
    return count;
}
bool memmap_find_free_region(uint64_t size, uint64_t align, uint64_t *out_base) {
    // Выравнивание должно быть ненулевой степенью двойки.
    if (status != MEMMAP_OK || out_base == nullptr || size == 0 || align == 0 ||
        (align & (align - 1)) != 0) {
        return false;
    }
    for (const auto &entry : entries) {
        // Исключаем недоступные области и сложения с переполнением.
        if (entry.type != MEMMAP_ENTRY_USABLE || entry.length > Max - entry.base ||
            align - 1 > Max - entry.base) {
            continue;
        }
        const uint64_t end = entry.base + entry.length;
        // Округляем начало вверх; маска корректна для степени двойки.
        const uint64_t start = (entry.base + align - 1) & ~(align - 1);
        // Проверка через разность исключает переполнение start + size.
        if (start <= end && size <= end - start) {
            *out_base = start;
            return true;
        }
    }
    return false;
}
void serial_print(const char *s) {
    // Сохраняем диагностику в памяти вместо обращения к UART.
    output += s;
}
}

namespace {
class PmmDeathTest : public ::testing::Test {
  protected:
    void SetUp() override {
        ::testing::FLAGS_gtest_death_test_style = "threadsafe";
        // Базовый сценарий описывает 16 физических фреймов; host-буфер хранит bitmap.
        entries = {{0, 16 * Page, MEMMAP_ENTRY_USABLE}};
        status = MEMMAP_OK;
        highest = 16 * Page;
        offset = reinterpret_cast<uintptr_t>(memory.data());
        // Маркер позволяет обнаружить запись за пределами используемых байтов bitmap.
        memory.fill(0xA5);
        output.clear();
    }
};

// Ошибки EXPECT/ASSERT в дочернем процессе превращаются в ненулевой код выхода.
template <typename F> void RunIsolated(F body) {
    // ASSERT внутри сценария возвращает управление сюда, а не завершает процесс.
    body();
    if (::testing::Test::HasFailure()) {
        const auto *result = ::testing::UnitTest::GetInstance()->current_test_info()->result();
        for (int i = 0; i < result->total_part_count(); ++i) {
            const auto &part = result->GetTestPartResult(i);
            if (part.failed()) {
                std::fprintf(stderr, "%s\n", part.message());
            }
        }
        std::fflush(nullptr);
        std::_Exit(EXIT_FAILURE);
    }
    std::_Exit(EXIT_SUCCESS);
}

// Проверяем согласованность трёх счётчиков, а не только число свободных фреймов.
void ExpectCounts(uint64_t total, uint64_t free) {
    EXPECT_EQ(total, pmm_get_total_frames());
    EXPECT_EQ(free, pmm_get_free_frames());
    EXPECT_EQ(total - free, pmm_get_used_frames());
}

// Каждый сценарий выполняется в новом процессе, не меняя статические поля PMM.
// До инициализации операции выделения и освобождения недоступны.
TEST_F(PmmDeathTest, InitialState) {
    ASSERT_EXIT((RunIsolated([&] {
            EXPECT_EQ(PMM_NOT_INITIALIZED, pmm_get_status());
            ExpectCounts(0, 0);
            EXPECT_EQ(0u, pmm_alloc_frame());
            EXPECT_FALSE(pmm_free_frame(Page));
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

// Ошибка зависимости сохраняется даже после восстановления карты памяти.
TEST_F(PmmDeathTest, MemmapNotReady) {
    ASSERT_EXIT((RunIsolated([&] {
            status = MEMMAP_NOT_INITIALIZED;
            EXPECT_EQ(PMM_ERR_MEMMAP_NOT_READY, pmm_init());
            status = MEMMAP_OK;
            EXPECT_EQ(PMM_ERR_MEMMAP_NOT_READY, pmm_init());
            ExpectCounts(0, 0);
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

// Нулевая верхняя граница не описывает ни одного физического фрейма.
TEST_F(PmmDeathTest, ZeroHighestAddress) {
    ASSERT_EXIT((RunIsolated([&] {
            highest = 0;
            EXPECT_EQ(PMM_ERR_NO_MEMORY, pmm_init());
            ExpectCounts(0, 0);
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

// Без HHDM нельзя получить доступ к физической памяти bitmap.
TEST_F(PmmDeathTest, ZeroHhdm) {
    ASSERT_EXIT((RunIsolated([&] {
            offset = 0;
            EXPECT_EQ(PMM_ERR_NO_MEMORY, pmm_init());
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

// Зарезервированная память не может использоваться для размещения bitmap.
TEST_F(PmmDeathTest, NoUsableRegion) {
    ASSERT_EXIT((RunIsolated([&] {
            entries = {{0, highest, MEMMAP_ENTRY_RESERVED}};
            EXPECT_EQ(PMM_ERR_NO_BITMAP_SPACE, pmm_init());
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

// Единственная нулевая страница зарезервирована, места под bitmap нет.
TEST_F(PmmDeathTest, OnlyZeroPage) {
    ASSERT_EXIT((RunIsolated([&] {
            highest = Page;
            entries = {{0, Page, MEMMAP_ENTRY_USABLE}};
            EXPECT_EQ(PMM_ERR_NO_BITMAP_SPACE, pmm_init());
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

TEST_F(PmmDeathTest, HhdmAddressOverflow) {
    ASSERT_EXIT((RunIsolated([&] {
            // При прибавлении физического адреса bitmap происходит переполнение.
            offset = Max - Page + 1;
            EXPECT_EQ(PMM_ERR_HHDM_OVERFLOW, pmm_init());
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

TEST_F(PmmDeathTest, HhdmEndOverflow) {
    ASSERT_EXIT((RunIsolated([&] {
            // Начальный адрес ещё представим, но конец bitmap выходит за предел uint64_t.
            offset = Max - Page;
            EXPECT_EQ(PMM_ERR_HHDM_OVERFLOW, pmm_init());
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

// Нулевая страница и страница bitmap должны оставаться занятыми.
TEST_F(PmmDeathTest, InitialCountsAndBitmap) {
    ASSERT_EXIT((RunIsolated([&] {
            ASSERT_EQ(PMM_OK, pmm_init());
            ExpectCounts(16, 14);
            // Два младших бита отмечают занятые фреймы 0 и 1.
            EXPECT_EQ(0x03u, memory[Page]);
            EXPECT_EQ(0x00u, memory[Page + 1]);
            // Сторожевые байты до и после двухбайтовой bitmap должны сохраниться.
            EXPECT_EQ(0xA5u, memory[Page - 1]);
            EXPECT_EQ(0xA5u, memory[Page + 2]);
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

// Повторный init не должен сбрасывать уже выполненные выделения.
TEST_F(PmmDeathTest, RepeatedInitialization) {
    ASSERT_EXIT((RunIsolated([&] {
            ASSERT_EQ(PMM_OK, pmm_init());
            ASSERT_NE(0u, pmm_alloc_frame());
            status = MEMMAP_ERR_EMPTY;
            EXPECT_EQ(PMM_OK, pmm_init());
            ExpectCounts(16, 13);
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

// Выделяем все страницы, включая переход через границу байта bitmap.
TEST_F(PmmDeathTest, AllocateUntilExhaustion) {
    ASSERT_EXIT((RunIsolated([&] {
            ASSERT_EQ(PMM_OK, pmm_init());
            for (uint64_t frame = 2; frame < 16; ++frame) {
                EXPECT_EQ(frame * Page, pmm_alloc_frame());
                ExpectCounts(16, 15 - frame);
            }
            EXPECT_EQ(0u, pmm_alloc_frame());
            ExpectCounts(16, 0);
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

// Освобождённый фрейм снова доступен для выделения.
TEST_F(PmmDeathTest, FreeAndReuse) {
    ASSERT_EXIT((RunIsolated([&] {
            ASSERT_EQ(PMM_OK, pmm_init());
            const auto addr = pmm_alloc_frame();
            ASSERT_NE(0u, addr);
            EXPECT_TRUE(pmm_free_frame(addr));
            ExpectCounts(16, 14);
            EXPECT_EQ(addr, pmm_alloc_frame());
            ExpectCounts(16, 13);
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

// Повторное освобождение не должно увеличивать счётчик свободных фреймов.
TEST_F(PmmDeathTest, DoubleFree) {
    ASSERT_EXIT((RunIsolated([&] {
            ASSERT_EQ(PMM_OK, pmm_init());
            const auto addr = pmm_alloc_frame();
            ASSERT_TRUE(pmm_free_frame(addr));
            EXPECT_FALSE(pmm_free_frame(addr));
            ExpectCounts(16, 14);
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

TEST_F(PmmDeathTest, InvalidFree) {
    ASSERT_EXIT((RunIsolated([&] {
            ASSERT_EQ(PMM_OK, pmm_init());
            // Проверяем нулевой, служебный, невыровненный, свободный и внешние адреса.
            for (uint64_t addr : {uint64_t{0}, Page, Page + 1, 2 * Page, 16 * Page, Max}) {
                EXPECT_FALSE(pmm_free_frame(addr));
            }
            ExpectCounts(16, 14);
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

// Частично доступные страницы не должны выделяться.
TEST_F(PmmDeathTest, PartialUsablePages) {
    ASSERT_EXIT((RunIsolated([&] {
            // Округление верхней границы вверх даёт семь учитываемых фреймов.
            highest = 6 * Page + 1;
            entries = {{Page, Page, MEMMAP_ENTRY_USABLE},
                       {2 * Page + 1, 4 * Page, MEMMAP_ENTRY_USABLE}};
            ASSERT_EQ(PMM_OK, pmm_init());
            // Только фреймы 3–5 полностью доступны и не заняты bitmap.
            ExpectCounts(7, 3);
            // Проверяем невозможность освобождения фрейма, недоступного для аллокации.
            EXPECT_FALSE(pmm_free_frame(2 * Page));
            EXPECT_FALSE(pmm_free_frame(6 * Page));
            for (uint64_t frame = 3; frame <= 5; ++frame) {
                EXPECT_EQ(frame * Page, pmm_alloc_frame());
            }
            EXPECT_EQ(0u, pmm_alloc_frame());
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

// Даже однобайтовое пересечение с reserved исключает целую страницу.
TEST_F(PmmDeathTest, ReservedOverlap) {
    ASSERT_EXIT((RunIsolated([&] {
            entries.push_back({4 * Page + 10, 1, MEMMAP_ENTRY_RESERVED});
            ASSERT_EQ(PMM_OK, pmm_init());
            ExpectCounts(16, 13);
            EXPECT_FALSE(pmm_free_frame(4 * Page));
            for (uint64_t frame = 2; frame < 16; ++frame) {
                if (frame != 4) {
                    EXPECT_EQ(frame * Page, pmm_alloc_frame());
                }
            }
            EXPECT_EQ(0u, pmm_alloc_frame());
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

// Пересечение usable не должно удваивать счётчик; пустая область ничего не меняет.
TEST_F(PmmDeathTest, OverlappingUsableEntries) {
    ASSERT_EXIT((RunIsolated([&] {
            entries.push_back({2 * Page, 8 * Page, MEMMAP_ENTRY_USABLE});
            entries.push_back({3 * Page, 0, MEMMAP_ENTRY_RESERVED});
            ASSERT_EQ(PMM_OK, pmm_init());
            ExpectCounts(16, 14);
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

// Дыры карты и все типы, кроме usable, остаются недоступными для аллокации.
TEST_F(PmmDeathTest, HolesAndNonUsableTypes) {
    ASSERT_EXIT((RunIsolated([&] {
            entries = {{Page, 3 * Page, MEMMAP_ENTRY_USABLE},
                       {5 * Page, Page, MEMMAP_ENTRY_ACPI_RECLAIMABLE},
                       {6 * Page, Page, MEMMAP_ENTRY_BOOTLOADER_RECLAIMABLE},
                       {7 * Page, Page, MEMMAP_ENTRY_KERNEL_AND_MODULES},
                       {8 * Page, Page, MEMMAP_ENTRY_FRAMEBUFFER},
                       {9 * Page, Page, MEMMAP_ENTRY_BAD_MEMORY},
                       {10 * Page, Page, MEMMAP_ENTRY_ACPI_NVS},
                       {11 * Page, Page, MEMMAP_ENTRY_UNKNOWN}};
            ASSERT_EQ(PMM_OK, pmm_init());
            // Из трёх usable-фреймов один занят bitmap, остаются фреймы 2 и 3.
            ExpectCounts(16, 2);
            for (uint64_t frame = 4; frame < 16; ++frame) {
                EXPECT_FALSE(pmm_free_frame(frame * Page));
            }
            EXPECT_EQ(2 * Page, pmm_alloc_frame());
            EXPECT_EQ(3 * Page, pmm_alloc_frame());
            EXPECT_EQ(0u, pmm_alloc_frame());
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

// Если первый кандидат пересекает reserved, выбирается следующий регион.
TEST_F(PmmDeathTest, BitmapFallback) {
    ASSERT_EXIT((RunIsolated([&] {
            entries = {{Page, Page, MEMMAP_ENTRY_USABLE},
                       {Page, 1, MEMMAP_ENTRY_RESERVED},
                       {2 * Page, 14 * Page, MEMMAP_ENTRY_USABLE}};
            ASSERT_EQ(PMM_OK, pmm_init());
            ExpectCounts(16, 13);
            // Проверяем невозможность освобождения фрейма, недоступного для аллокации.
            EXPECT_FALSE(pmm_free_frame(2 * Page));
            EXPECT_EQ(3 * Page, pmm_alloc_frame());
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

// Сверяем статистику и физический адрес bitmap в диагностическом сообщении.
TEST_F(PmmDeathTest, SummarySuccess) {
    ASSERT_EXIT((RunIsolated([&] {
            ASSERT_EQ(PMM_OK, pmm_init());
            pmm_print_summary();
            EXPECT_EQ("[OK] PMM: total=16, free=14, used=2, bitmap=0x1000\n", output);
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

// При ошибке PMM выводит код состояния вместо статистики.
TEST_F(PmmDeathTest, SummaryError) {
    ASSERT_EXIT((RunIsolated([&] {
            status = MEMMAP_NOT_INITIALIZED;
            ASSERT_EQ(PMM_ERR_MEMMAP_NOT_READY, pmm_init());
            pmm_print_summary();
            EXPECT_EQ("[WARN] PMM: unavailable (status=2)\n", output);
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}
} // namespace
