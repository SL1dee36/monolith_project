/**
 * @file test_heap.cpp
 * @brief Модульные host-тесты аллокатора кучи ядра (`src/mm/heap.c`) на базе GoogleTest.
 *
 * @details
 * Зачем нужен этот файл:
 *   Проверяет `heap_init`, `kmalloc`, `kzalloc`, `kfree` и `heap_get_stats` на реальных
 *   сценариях: выравнивание на 16 байт, разбиение и слияние малых блоков (coalescing),
 *   крупные многостраничные аллокации, обнуление в `kzalloc`, защиту от double-free и
 *   чужих указателей, а также корректное поведение при нехватке памяти (OOM).
 *
 * Как устроены моки (заглушки):
 *   - `mock_ram` имитирует 64 физических фрейма (по 4 KiB) поверх HHDM.
 *   - Заглушки `pmm_alloc_frame()` / `pmm_free_frame()` позволяют тестировать даже
 *     фрагментацию (непрерывные vs несмежные фреймы через `mock_force_non_contiguous`).
 */

#include <gtest/gtest.h>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <string>
#include <array>

extern "C" {
#include "idt/idt.h"
#include "mm/heap.h"
#include "mm/memmap.h"
#include "mm/pmm.h"
}

// Модель физической памяти и заглушки PMM/HHDM.
#define MOCK_FRAME_COUNT 64U

// Дополнительная страница резервирует физический адрес 0 как признак ошибки.
alignas(4096) static uint8_t mock_ram[(MOCK_FRAME_COUNT + 1U) * PMM_PAGE_SIZE];
// Карта занятости и счётчик свободных фреймов моделируют состояние PMM.
static bool mock_frame_used[MOCK_FRAME_COUNT];
static uint64_t mock_free_frames = MOCK_FRAME_COUNT;
static pmm_status_t mock_pmm_status = PMM_OK;
// HHDM преобразует физическое смещение в указатель на тестовый массив.
static uint64_t mock_hhdm_offset = 0U;
// Флаг позволяет намеренно выдавать несмежные физические фреймы.
static bool mock_force_non_contiguous = false;
static std::string serial_output;

static void mock_reset_pmm(void) {
    // Заполняем память ненулевым шаблоном для проверки обнуления kzalloc.
    memset(mock_ram, 0xCC, sizeof(mock_ram));
    memset(mock_frame_used, 0, sizeof(mock_frame_used));
    mock_free_frames = MOCK_FRAME_COUNT;
    mock_pmm_status = PMM_OK;
    mock_hhdm_offset = (uint64_t)(uintptr_t)mock_ram;
    mock_force_non_contiguous = false;
}

extern "C" pmm_status_t pmm_get_status(void) {
    return mock_pmm_status;
}

extern "C" uint64_t memmap_get_hhdm_offset(void) {
    return mock_hhdm_offset;
}

extern "C" uint64_t pmm_get_free_frames(void) {
    return mock_free_frames;
}

// Подмена PMM возвращает физические адреса, а не указатели процесса.
extern "C" uint64_t pmm_alloc_frame(void) {
    if (mock_pmm_status != PMM_OK || mock_free_frames == 0U) {
        return 0U;
    }

    if (mock_force_non_contiguous) {
        /* Выдаём кадры с шагом 2, чтобы проверить откат крупной аллокации. */
        for (uint64_t i = 0U; i < MOCK_FRAME_COUNT; i += 2U) {
            if (!mock_frame_used[i]) {
                mock_frame_used[i] = true;
                mock_free_frames--;
                return (i + 1U) * PMM_PAGE_SIZE;
            }
        }
        return 0U;
    }

    // В обычном режиме выбираем первый свободный фрейм.
    for (uint64_t i = 0U; i < MOCK_FRAME_COUNT; i++) {
        if (!mock_frame_used[i]) {
            mock_frame_used[i] = true;
            mock_free_frames--;
            return (i + 1U) * PMM_PAGE_SIZE;
        }
    }
    return 0U;
}

extern "C" bool pmm_free_frame(uint64_t phys_addr) {
    // Проверяем выравнивание и исключаем зарезервированный нулевой фрейм.
    if (phys_addr == 0U || (phys_addr % PMM_PAGE_SIZE) != 0U) {
        return false;
    }
    // Индекс смещён на единицу; повторное освобождение отклоняется.
    uint64_t idx = (phys_addr / PMM_PAGE_SIZE) - 1U;
    if (idx >= MOCK_FRAME_COUNT || !mock_frame_used[idx]) {
        return false;
    }
    mock_frame_used[idx] = false;
    mock_free_frames++;
    return true;
}

// Сохраняем диагностические сообщения без аппаратного доступа к UART.
extern "C" void serial_print(const char *str) {
    serial_output += str;
}

namespace {
class HeapDeathTest : public ::testing::Test {
  protected:
    void SetUp() override {
        // Отдельный процесс изолирует статическое состояние аллокатора.
        ::testing::FLAGS_gtest_death_test_style = "threadsafe";
        mock_reset_pmm();
        serial_output.clear();
    }
};

// Каждый сценарий запускается в новом процессе: статическое состояние heap.c
// не требует сброса через дополнительный API ядра.
template <typename F> void RunIsolated(F body) {
    body();
    // Передаём сообщения об ошибках дочернего процесса через stderr.
    if (::testing::Test::HasFailure()) {
        const auto *result = ::testing::UnitTest::GetInstance()->current_test_info()->result();
        for (int i = 0; i < result->total_part_count(); ++i) {
            const auto &part = result->GetTestPartResult(i);
            if (part.failed()) {
                std::fprintf(stderr, "%s\n", part.message());
            }
        }
        std::exit(EXIT_FAILURE);
    }
    std::exit(EXIT_SUCCESS);
}

// До инициализации выделение и получение статистики недоступны.
TEST_F(HeapDeathTest, PreInitGuards) {
    ASSERT_EXIT((RunIsolated([&] {
            ASSERT_TRUE(heap_get_status() == HEAP_NOT_INITIALIZED);
            ASSERT_TRUE(kmalloc(32) == nullptr);
            ASSERT_TRUE(kzalloc(32) == nullptr);
            kfree(nullptr);

            heap_stats_t stats;
            ASSERT_TRUE(!heap_get_stats(&stats));
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

// Проверяем начальную страницу, выравнивание, статистику и слияние блоков.
TEST_F(HeapDeathTest, InitAndBasicAllocFree) {
    ASSERT_EXIT((RunIsolated([&] {
            ASSERT_TRUE(heap_init() == HEAP_OK);
            ASSERT_TRUE(heap_init() == HEAP_OK); /* Идемпотентность */
            ASSERT_TRUE(heap_get_status() == HEAP_OK);
            ASSERT_TRUE(mock_free_frames == MOCK_FRAME_COUNT - 1U);

            // Нулевые размеры и размеры с риском переполнения должны отклоняться.
            ASSERT_TRUE(kmalloc(0) == nullptr);
            ASSERT_TRUE(kzalloc(0) == nullptr);
            ASSERT_TRUE(kmalloc(SIZE_MAX) == nullptr);
            ASSERT_TRUE(kmalloc(SIZE_MAX - 8U) == nullptr);

            // Разные размеры проверяют выравнивание даже для однобайтового запроса.
            void *a = kmalloc(1);
            void *b = kmalloc(24);
            void *c = kmalloc(100);
            ASSERT_TRUE(a != nullptr && b != nullptr && c != nullptr);
            ASSERT_TRUE(((uintptr_t)a % HEAP_ALIGNMENT) == 0U);
            ASSERT_TRUE(((uintptr_t)b % HEAP_ALIGNMENT) == 0U);
            ASSERT_TRUE(((uintptr_t)c % HEAP_ALIGNMENT) == 0U);

            // Различные шаблоны позволяют обнаружить перекрытие выделенных областей.
            memset(a, 0x11, 1);
            memset(b, 0x22, 24);
            memset(c, 0x33, 100);

            // Статистика учитывает запрошенные байты, а не выровненные размеры.
            heap_stats_t stats;
            ASSERT_TRUE(heap_get_stats(&stats));
            ASSERT_TRUE(stats.active_allocations == 3U);
            ASSERT_TRUE(stats.allocated_bytes == 125U);
            ASSERT_TRUE(stats.total_pages == 1U);

            /* Проверка отсутствия перекрытия данных */
            ASSERT_TRUE(((uint8_t *)a)[0] == 0x11);
            for (size_t i = 0; i < 24; i++) {
                ASSERT_TRUE(((uint8_t *)b)[i] == 0x22);
            }
            for (size_t i = 0; i < 100; i++) {
                ASSERT_TRUE(((uint8_t *)c)[i] == 0x33);
            }

            /* Освобождение в произвольном порядке (проверка слияния с обеих сторон) */
            kfree(b);
            kfree(a);
            kfree(c);

            ASSERT_TRUE(heap_get_stats(&stats));
            ASSERT_TRUE(stats.active_allocations == 0U);
            ASSERT_TRUE(stats.allocated_bytes == 0U);
            ASSERT_TRUE(stats.total_pages == 1U);
            ASSERT_TRUE(stats.free_bytes == 4000U); /* Полное слияние обратно в один блок */
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

// Проверяем обнуление ранее использованной и заполненной памяти.
TEST_F(HeapDeathTest, KzallocZeroesDirtyMemory) {
    ASSERT_EXIT((RunIsolated([&] {
            ASSERT_EQ(HEAP_OK, heap_init());
            // Создаём загрязнённый блок, затем возвращаем его аллокатору.
            uint8_t *dirty = (uint8_t *)kmalloc(256);
            ASSERT_TRUE(dirty != nullptr);
            memset(dirty, 0xA5, 256);
            kfree(dirty);

            // Повторное выделение должно вернуть полностью обнулённую область.
            uint8_t *clean = (uint8_t *)kzalloc(256);
            ASSERT_TRUE(clean != nullptr);
            ASSERT_TRUE(((uintptr_t)clean % HEAP_ALIGNMENT) == 0U);
            for (size_t i = 0; i < 256; i++) {
                ASSERT_TRUE(clean[i] == 0U);
            }
            kfree(clean);
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

// Некорректные указатели и двойное освобождение не должны менять учёт памяти.
TEST_F(HeapDeathTest, InvalidAndDoubleFree) {
    ASSERT_EXIT((RunIsolated([&] {
            ASSERT_EQ(HEAP_OK, heap_init());
            uint8_t *p = (uint8_t *)kmalloc(64);
            ASSERT_TRUE(p != nullptr);

            /* Невыровненный, внутренний и чужой (стековый) указатели должны игнорироваться */
            int stack_var = 42;
            kfree(nullptr);
            kfree(p + 1);
            kfree(p + 16);
            kfree(&stack_var);
            kfree((void *)(uintptr_t)0x12340U);

            // После всех ошибочных освобождений исходный блок остаётся активным.
            heap_stats_t stats;
            ASSERT_TRUE(heap_get_stats(&stats));
            ASSERT_TRUE(stats.active_allocations == 1U);
            ASSERT_TRUE(stats.allocated_bytes == 64U);

            kfree(p);
            kfree(p); /* Double-free не должен ломать статистику и список */

            ASSERT_TRUE(heap_get_stats(&stats));
            ASSERT_TRUE(stats.active_allocations == 0U);
            ASSERT_TRUE(stats.allocated_bytes == 0U);
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

// Проверяем расширение кучи малыми блоками и возврат лишних страниц.
TEST_F(HeapDeathTest, MultiPageSmallGrowthAndReclaim) {
    ASSERT_EXIT((RunIsolated([&] {
            ASSERT_EQ(HEAP_OK, heap_init());
            /* 10 блоков по 1000 байт потребуют несколько 4 KiB страниц PMM. */
            void *ptrs[10];
            for (size_t i = 0; i < 10; i++) {
                ptrs[i] = kmalloc(1000);
                ASSERT_TRUE(ptrs[i] != nullptr);
                memset(ptrs[i], (int)(0x40 + i), 1000);
            }

            heap_stats_t stats;
            ASSERT_TRUE(heap_get_stats(&stats));
            ASSERT_TRUE(stats.active_allocations == 10U);
            ASSERT_TRUE(stats.total_pages >= 3U);

            // Проверяем сохранность каждого шаблона перед освобождением блока.
            for (size_t i = 0; i < 10; i++) {
                uint8_t *buf = (uint8_t *)ptrs[i];
                for (size_t j = 0; j < 1000; j++) {
                    ASSERT_TRUE(buf[j] == (uint8_t)(0x40 + i));
                }
                kfree(ptrs[i]);
            }

            /* Все дополнительные страницы должны вернуться в PMM, осталась 1 «тёплая». */
            ASSERT_TRUE(heap_get_stats(&stats));
            ASSERT_TRUE(stats.active_allocations == 0U);
            ASSERT_TRUE(stats.allocated_bytes == 0U);
            ASSERT_TRUE(stats.total_pages == 1U);
            ASSERT_TRUE(mock_free_frames == MOCK_FRAME_COUNT - 1U);
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

// Крупные блоки требуют смежных фреймов; отказ должен быть обратимым.
TEST_F(HeapDeathTest, LargeAllocationsAndRollback) {
    ASSERT_EXIT((RunIsolated([&] {
            ASSERT_EQ(HEAP_OK, heap_init());
            // Сохраняем число свободных фреймов без учёта уже занятой начальной страницы.
            uint64_t free_before = mock_free_frames;

            // Запрос 10000 байт проверяет выделение нескольких страниц и обнуление.
            uint8_t *big = (uint8_t *)kzalloc(10000);
            ASSERT_TRUE(big != nullptr);
            ASSERT_TRUE(((uintptr_t)big % HEAP_ALIGNMENT) == 0U);
            for (size_t i = 0; i < 10000; i++) {
                ASSERT_TRUE(big[i] == 0U);
            }
            memset(big, 0x5A, 10000);

            heap_stats_t stats;
            ASSERT_TRUE(heap_get_stats(&stats));
            ASSERT_TRUE(stats.active_allocations == 1U);
            ASSERT_TRUE(stats.allocated_bytes == 10000U);
            ASSERT_TRUE(stats.total_pages == 1U + 3U); /* 10000 + 48 = 10048 -> 3 страницы */

            // Освобождение крупного блока должно вернуть все его страницы.
            kfree(big);
            kfree(big); /* Double-free крупного блока */
            ASSERT_TRUE(mock_free_frames == free_before);

            /* При несмежных фреймах крупная аллокация возвращает nullptr без утечки фреймов. */
            mock_force_non_contiguous = true;
            ASSERT_TRUE(kmalloc(9000) == nullptr);
            ASSERT_TRUE(mock_free_frames == free_before);
            mock_force_non_contiguous = false;

            /* Запрос больше доступной памяти возвращает nullptr без утечек. */
            ASSERT_TRUE(kmalloc(MOCK_FRAME_COUNT * PMM_PAGE_SIZE * 2U) == nullptr);
            ASSERT_TRUE(mock_free_frames == free_before);
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

// Ошибка неготового PMM сохраняется при повторном вызове heap_init.
TEST_F(HeapDeathTest, PmmNotReady) {
    ASSERT_EXIT((RunIsolated([&] {
            mock_pmm_status = PMM_NOT_INITIALIZED;
            EXPECT_EQ(HEAP_ERR_PMM_NOT_READY, heap_init());
            mock_pmm_status = PMM_OK;
            EXPECT_EQ(HEAP_ERR_PMM_NOT_READY, heap_init());
            EXPECT_EQ(MOCK_FRAME_COUNT, mock_free_frames);
            EXPECT_EQ(nullptr, kmalloc(16));
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

// Без HHDM невозможно преобразовать физический адрес в указатель кучи.
TEST_F(HeapDeathTest, MissingHhdm) {
    ASSERT_EXIT((RunIsolated([&] {
            mock_hhdm_offset = 0;
            EXPECT_EQ(HEAP_ERR_NO_HHDM, heap_init());
            EXPECT_EQ(MOCK_FRAME_COUNT, mock_free_frames);
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

// Имитируем исчерпание PMM ещё до выделения начальной страницы.
TEST_F(HeapDeathTest, NoInitialFrame) {
    ASSERT_EXIT((RunIsolated([&] {
            mock_free_frames = 0;
            EXPECT_EQ(HEAP_ERR_OUT_OF_MEMORY, heap_init());
            EXPECT_EQ(nullptr, kmalloc(16));
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

// Проверяем откат при переполнении суммы физического адреса и HHDM.
TEST_F(HeapDeathTest, HhdmOverflowRollsBack) {
    ASSERT_EXIT((RunIsolated([&] {
            // Первый ненулевой физический адрес при таком смещении вызывает переполнение.
            mock_hhdm_offset = UINT64_MAX - PMM_PAGE_SIZE + 1;
            EXPECT_EQ(HEAP_ERR_OUT_OF_MEMORY, heap_init());
            EXPECT_EQ(MOCK_FRAME_COUNT, mock_free_frames);
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

// Нулевой указатель для статистики должен отклоняться даже после инициализации.
TEST_F(HeapDeathTest, NullStats) {
    ASSERT_EXIT((RunIsolated([&] {
            ASSERT_EQ(HEAP_OK, heap_init());
            EXPECT_FALSE(heap_get_stats(nullptr));
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

// Проверяем границы выравнивания и переход от малых к крупным блокам.
TEST_F(HeapDeathTest, AllocationBoundaries) {
    ASSERT_EXIT((RunIsolated([&] {
            ASSERT_EQ(HEAP_OK, heap_init());
            for (size_t size : {1U, 15U, 16U, 17U, 3999U, 4000U, 4001U, 4096U, 4097U}) {
                // При ошибке выводится конкретный размер проверяемого запроса.
                SCOPED_TRACE(size);
                auto *ptr = static_cast<uint8_t *>(kzalloc(size));
                ASSERT_NE(nullptr, ptr);
                EXPECT_EQ(0U, reinterpret_cast<uintptr_t>(ptr) % HEAP_ALIGNMENT);
                for (size_t i = 0; i < size; ++i) {
                    ASSERT_EQ(0U, ptr[i]);
                }
                // Запись последнего байта проверяет доступность всей запрошенной области.
                ptr[size - 1] = 0xAB;
                heap_stats_t stats{};
                ASSERT_TRUE(heap_get_stats(&stats));
                EXPECT_EQ(size, stats.allocated_bytes);
                // Ожидаемое число страниц учитывает начальную страницу и служебные данные.
                EXPECT_EQ(size <= 4000 ? 1U : (size <= 4048 ? 2U : 3U), stats.total_pages);
                // Каждая итерация должна вернуть дополнительные страницы в PMM.
                kfree(ptr);
                EXPECT_EQ(MOCK_FRAME_COUNT - 1U, mock_free_frames);
            }
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

// Проверяем отказ при полном исчерпании и восстановление после освобождения.
TEST_F(HeapDeathTest, ExhaustionAndRecovery) {
    ASSERT_EXIT((RunIsolated([&] {
            ASSERT_EQ(HEAP_OK, heap_init());
            // Блоки по 4000 байт занимают доступные страницы модели.
            std::array<void *, MOCK_FRAME_COUNT> blocks{};
            for (auto &ptr : blocks) {
                ptr = kmalloc(4000);
                ASSERT_NE(nullptr, ptr);
            }
            EXPECT_EQ(0U, mock_free_frames);
            EXPECT_EQ(nullptr, kmalloc(1));
            // Освобождаем один блок и проверяем возможность повторного выделения.
            kfree(blocks[0]);
            blocks[0] = kmalloc(4000);
            ASSERT_NE(nullptr, blocks[0]);
            for (auto ptr : blocks) {
                kfree(ptr);
            }
            EXPECT_EQ(MOCK_FRAME_COUNT - 1U, mock_free_frames);
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

// До инициализации диагностический вывод должен сообщать о недоступности кучи.
TEST_F(HeapDeathTest, SummaryBeforeInit) {
    ASSERT_EXIT((RunIsolated([&] {
            heap_print_summary();
            EXPECT_EQ("[WARN] HEAP: unavailable (status=1)\n", serial_output);
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

// После инициализации проверяем точный формат начальной статистики.
TEST_F(HeapDeathTest, SummaryAfterInit) {
    ASSERT_EXIT((RunIsolated([&] {
            ASSERT_EQ(HEAP_OK, heap_init());
            heap_print_summary();
            EXPECT_EQ("[OK] HEAP: pages=1, allocs=0, used=0B, free=4000B\n", serial_output);
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

// Удаляем крупные блоки в порядке, отличном от порядка выделения.
TEST_F(HeapDeathTest, LargeListUnlink) {
    ASSERT_EXIT((RunIsolated([&] {
            ASSERT_EQ(HEAP_OK, heap_init());
            void *a = kmalloc(5000);
            void *b = kmalloc(6000);
            void *c = kmalloc(7000);
            ASSERT_NE(nullptr, a);
            ASSERT_NE(nullptr, b);
            ASSERT_NE(nullptr, c);
            // Освобождение среднего блока проверяет сохранность связей списка.
            kfree(b);
            kfree(c);
            kfree(a);
            // После удаления всех крупных блоков должна остаться только начальная страница.
            heap_stats_t stats{};
            ASSERT_TRUE(heap_get_stats(&stats));
            EXPECT_EQ(0U, stats.active_allocations);
            EXPECT_EQ(0U, stats.allocated_bytes);
            EXPECT_EQ(1U, stats.total_pages);
            EXPECT_EQ(MOCK_FRAME_COUNT - 1U, mock_free_frames);
    })), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

} // namespace
