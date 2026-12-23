/**
 * @file test_vmm.cpp
 * @brief Модульные host-тесты менеджера виртуальной памяти VMM (`src/mm/vmm.c`).
 *
 * @details
 * Зачем нужен этот файл:
 *   Проверяет 4-уровневую трансляцию адресов x86-64 (`PML4 -> PDPT -> PD -> PT`),
 *   отображение и снятие отображения страниц (`vmm_map_page` / `vmm_unmap_page`),
 *   поддержку больших страниц (2 MiB / 1 GiB), откат при нехватке памяти (OOM),
 *   проверку канонических адресов и инвалидацию кэша TLB (`invlpg`).
 *
 * Как устроены моки (заглушки):
 *   - Массив `mock_ram` (33 страницы по 4 KiB) имитирует физические фреймы PMM через HHDM.
 *   - В режиме `MONOLITH_HOST_TEST` модуль `vmm.c` вызывает `vmm_test_read_cr3()`,
 *     `vmm_test_write_cr3()` и `vmm_test_invlpg()`, позволяя отслеживать переключения
 *     адресных пространств и сброс TLB без привилегированных инструкций CPU.
 */

#include <gtest/gtest.h>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>

extern "C" {
#include "idt/idt.h"
#include "mm/memmap.h"
#include "mm/pmm.h"
#include "mm/vmm.h"
}

// Модель физической памяти: нулевой фрейм зарезервирован.
#define MOCK_FRAME_COUNT 32U

// Выравнивание массива позволяет моделировать страницы и таблицы по 4 КиБ.
alignas(4096) static uint8_t mock_ram[(MOCK_FRAME_COUNT + 1U) * VMM_PAGE_SIZE];
// Индекс массива соответствует физическому фрейму с номером i + 1.
static bool mock_frame_used[MOCK_FRAME_COUNT];
static uint64_t mock_free_frames = MOCK_FRAME_COUNT;
static pmm_status_t mock_pmm_status = PMM_OK;
// Смещение HHDM связывает тестовый физический адрес с адресом в процессе.
static uint64_t mock_hhdm_offset = 0ULL;
// CR3 хранит имитируемый адрес корневой таблицы и возможные служебные биты.
static uint64_t mock_cr3 = 0ULL;
// Счётчики позволяют проверить операции с TLB без привилегированных инструкций.
static uint64_t mock_cr3_writes = 0ULL;
static uint64_t mock_invlpg_calls = 0ULL;
static uint64_t mock_last_invlpg_addr = 0ULL;
// Лимит успешных выделений используется для воспроизводимого отказа PMM.
static uint64_t mock_alloc_limit = UINT64_MAX;
static uint64_t mock_alloc_calls = 0ULL;
static std::string serial_output;

// Точки подмены доступны VMM при сборке в режиме MONOLITH_HOST_TEST.
extern "C" uint64_t vmm_test_read_cr3(void);
extern "C" void vmm_test_write_cr3(uint64_t val);
extern "C" void vmm_test_invlpg(uint64_t virt_addr);

extern "C" uint64_t vmm_test_read_cr3(void) {
    return mock_cr3;
}

// Перезапись CR3 фиксируется как отдельная операция.
extern "C" void vmm_test_write_cr3(uint64_t val) {
    mock_cr3 = val;
    mock_cr3_writes++;
}

// Запоминаем адрес инвалидации, не выполняя настоящую инструкцию invlpg.
extern "C" void vmm_test_invlpg(uint64_t virt_addr) {
    mock_invlpg_calls++;
    mock_last_invlpg_addr = virt_addr;
}

extern "C" pmm_status_t pmm_get_status(void) {
    return mock_pmm_status;
}

extern "C" uint64_t memmap_get_hhdm_offset(void) {
    return mock_hhdm_offset;
}

// Нулевой физический адрес обозначает отказ выделения.
extern "C" uint64_t pmm_alloc_frame(void) {
    if (mock_pmm_status != PMM_OK || mock_free_frames == 0ULL ||
        mock_alloc_calls >= mock_alloc_limit) {
        return 0ULL;
    }
    // Выбираем первый свободный фрейм и обновляем учёт ресурсов.
    for (uint64_t i = 0ULL; i < MOCK_FRAME_COUNT; i++) {
        if (!mock_frame_used[i]) {
            mock_frame_used[i] = true;
            mock_free_frames--;
            mock_alloc_calls++;
            return (i + 1ULL) * VMM_PAGE_SIZE;
        }
    }
    return 0ULL;
}

extern "C" bool pmm_free_frame(uint64_t phys_addr) {
    // Отклоняем нулевые и невыровненные адреса до вычисления индекса.
    if (phys_addr == 0ULL || (phys_addr % VMM_PAGE_SIZE) != 0ULL) {
        return false;
    }
    // Проверяем принадлежность фрейма пулу и исключаем повторное освобождение.
    uint64_t idx = (phys_addr / VMM_PAGE_SIZE) - 1ULL;
    if (idx >= MOCK_FRAME_COUNT || !mock_frame_used[idx]) {
        return false;
    }
    mock_frame_used[idx] = false;
    mock_free_frames++;
    return true;
}

// Диагностика сохраняется в памяти вместо обращения к UART.
extern "C" void serial_print(const char *str) {
    serial_output += str;
}

// Восстанавливаем исходное состояние модели перед каждым тестом.
static void setup_mock_env() {
    serial_output.clear();
    memset(mock_ram, 0, sizeof(mock_ram));
    memset(mock_frame_used, 0, sizeof(mock_frame_used));
    mock_free_frames = MOCK_FRAME_COUNT;
    mock_pmm_status = PMM_OK;
    mock_hhdm_offset = (uint64_t)(uintptr_t)mock_ram;
    mock_alloc_limit = UINT64_MAX;
    mock_alloc_calls = 0ULL;
    mock_cr3_writes = 0ULL;
    mock_invlpg_calls = 0ULL;
    mock_last_invlpg_addr = 0ULL;

    /* Выделяем первый фрейм под корневую PML4 ядра */
    mock_cr3 = pmm_alloc_frame();
    ASSERT_NE(mock_cr3, 0ULL);
    // Не учитываем выделение PML4 в лимите последующих операций.
    mock_alloc_calls = 0ULL;
}

namespace {
class VmmDeathTest : public ::testing::Test {
protected:
    void SetUp() override {
        // Режим threadsafe повторно запускает тестовый процесс для ASSERT_EXIT.
        ::testing::FLAGS_gtest_death_test_style = "threadsafe";
        setup_mock_env();
    }
};

// Каждый сценарий выполняется в новом процессе: статическое состояние VMM не сбрасывается.
// Ошибки GoogleTest преобразуются в ненулевой код завершения дочернего процесса.
template <typename F>
void RunIsolated(F scenario) {
    scenario();
    std::exit(::testing::Test::HasFailure() ? EXIT_FAILURE : EXIT_SUCCESS);
}

// Доступ к таблице в имитируемой физической памяти.
// Маска удаляет флаги записи таблицы и оставляет физический адрес страницы.
uint64_t *Table(uint64_t phys) {
    return reinterpret_cast<uint64_t *>(mock_ram + (phys & 0x000FFFFFFFFFF000ULL));
}

// Проверяем защиту публичных операций до инициализации.
TEST_F(VmmDeathTest, PreInitGuards) {
    ASSERT_EXIT((RunIsolated([&] {
        ASSERT_TRUE(vmm_get_status() == VMM_NOT_INITIALIZED);
        ASSERT_TRUE(vmm_get_kernel_space() == NULL);
        ASSERT_TRUE(!vmm_map_page(NULL, 0x1000ULL, 0x2000ULL, VMM_PAGE_WRITE));
        ASSERT_TRUE(!vmm_unmap_page(NULL, 0x1000ULL));

        uint64_t phys = 0ULL;
        ASSERT_TRUE(!vmm_virt_to_phys(NULL, 0x1000ULL, &phys, NULL));
    })), ::testing::ExitedWithCode(0), "");
}

// Проверяем отображение, смещение внутри страницы и инвалидацию TLB.
TEST_F(VmmDeathTest, MapUnmapTranslate) {
    ASSERT_EXIT((RunIsolated([&] {
        // Повторная инициализация должна сохранить уже созданное пространство ядра.
        ASSERT_TRUE(vmm_init() == VMM_OK);
        ASSERT_TRUE(vmm_init() == VMM_OK);
        ASSERT_TRUE(vmm_get_status() == VMM_OK);

        vmm_space_t *kspace = vmm_get_kernel_space();
        ASSERT_TRUE(kspace != NULL);
        ASSERT_TRUE(kspace->pml4_phys == mock_cr3);

        // Используем канонический адрес верхней половины и выровненный физический адрес.
        uint64_t virt = 0xFFFF800000400000ULL;
        uint64_t phys = 0x0000000000123000ULL;
        uint64_t flags = VMM_PAGE_WRITE | VMM_PAGE_NX;

        // Отображение активного пространства должно инвалидировать соответствующую страницу.
        ASSERT_TRUE(vmm_map_page(kspace, virt, phys, flags));
        ASSERT_TRUE(mock_invlpg_calls == 1ULL);
        ASSERT_TRUE(mock_last_invlpg_addr == virt);

        /* Трансляция с невыровненным смещением внутри 4 KiB страницы */
        uint64_t out_phys = 0ULL;
        uint64_t out_flags = 0ULL;
        ASSERT_TRUE(vmm_virt_to_phys(kspace, virt + 0x2A8ULL, &out_phys, &out_flags));
        ASSERT_TRUE(out_phys == phys + 0x2A8ULL);
        ASSERT_TRUE((out_flags & (VMM_PAGE_PRESENT | VMM_PAGE_WRITE | VMM_PAGE_NX)) ==
               (VMM_PAGE_PRESENT | VMM_PAGE_WRITE | VMM_PAGE_NX));

        /* Снятие отображения и проверка TLB + отсутствия трансляции */
        ASSERT_TRUE(vmm_unmap_page(kspace, virt));
        ASSERT_TRUE(mock_invlpg_calls == 2ULL);
        ASSERT_TRUE(mock_last_invlpg_addr == virt);
        // После unmap трансляция и повторное снятие отображения должны завершиться отказом.
        ASSERT_TRUE(!vmm_virt_to_phys(kspace, virt, &out_phys, &out_flags));
        ASSERT_TRUE(!vmm_unmap_page(kspace, virt));
    })), ::testing::ExitedWithCode(0), "");
}

// Отклоняем некорректные адреса и проверяем перезапись CR3.
TEST_F(VmmDeathTest, ValidationAndTlbFlush) {
    ASSERT_EXIT((RunIsolated([&] {
        ASSERT_EQ(vmm_init(), VMM_OK);
        /* Неканонические и невыровненные адреса отклоняются */
        ASSERT_TRUE(!vmm_map_page(NULL, 0x0000800000000000ULL, 0x1000ULL, VMM_PAGE_WRITE));
        ASSERT_TRUE(!vmm_map_page(NULL, 0xFFFF7FFF00000000ULL, 0x1000ULL, VMM_PAGE_WRITE));
        ASSERT_TRUE(!vmm_map_page(NULL, 0x1234ULL, 0x1000ULL, VMM_PAGE_WRITE));
        ASSERT_TRUE(!vmm_map_page(NULL, 0x2000ULL, 0x1001ULL, VMM_PAGE_WRITE));
        ASSERT_TRUE(!vmm_unmap_page(NULL, 0x0000800000000000ULL));
        ASSERT_TRUE(!vmm_unmap_page(NULL, 0x1234ULL));

        uint64_t phys = 0ULL;
        ASSERT_TRUE(!vmm_virt_to_phys(NULL, 0x0000800000000000ULL, &phys, NULL));

        // Полная очистка TLB проверяется по числу записей в CR3.
        uint64_t before_writes = mock_cr3_writes;
        vmm_flush_tlb();
        ASSERT_TRUE(mock_cr3_writes == before_writes + 1ULL);
    })), ::testing::ExitedWithCode(0), "");
}

// Проверяем откат выделения и работу неактивного пространства.
TEST_F(VmmDeathTest, RollbackAndInactiveSpace) {
    ASSERT_EXIT((RunIsolated([&] {
        ASSERT_EQ(vmm_init(), VMM_OK);
        uint64_t free_before = mock_free_frames;

        /* Разрешаем выделить только 2 таблицы (PDPT и PD), на 3-й (PT) имитируем OOM */
        mock_alloc_calls = 0ULL;
        mock_alloc_limit = 2ULL;
        ASSERT_TRUE(!vmm_map_page(NULL, 0x0000400000000000ULL, 0x5000ULL, VMM_PAGE_WRITE));
        ASSERT_TRUE(mock_free_frames == free_before); /* Ни один фрейм не утёк */
        mock_alloc_limit = UINT64_MAX;

        /* Неактивное адресное пространство не вызывает invlpg */
        uint64_t other_pml4 = pmm_alloc_frame();
        ASSERT_TRUE(other_pml4 != 0ULL);
        memset((void *)(uintptr_t)(mock_hhdm_offset + other_pml4), 0, VMM_PAGE_SIZE);
        vmm_space_t other_space{other_pml4};

        // Запоминаем расход фреймов после создания отдельной корневой таблицы.
        uint64_t invlpg_before = mock_invlpg_calls;
        uint64_t other_free_before = mock_free_frames;
        ASSERT_TRUE(vmm_map_page(&other_space, 0x400000ULL, 0x9000ULL, VMM_PAGE_USER | VMM_PAGE_WRITE));
        ASSERT_TRUE(mock_invlpg_calls == invlpg_before);
        // Для нового отображения требуются три промежуточные таблицы.
        ASSERT_TRUE(mock_free_frames == other_free_before - 3ULL);

        uint64_t out_phys = 0ULL;
        uint64_t out_flags = 0ULL;
        ASSERT_TRUE(vmm_virt_to_phys(&other_space, 0x400000ULL, &out_phys, &out_flags));
        ASSERT_TRUE(out_phys == 0x9000ULL);
        ASSERT_TRUE((out_flags & VMM_PAGE_USER) != 0ULL);

        ASSERT_TRUE(vmm_unmap_page(&other_space, 0x400000ULL));
        ASSERT_TRUE(mock_invlpg_calls == invlpg_before);
        ASSERT_TRUE(mock_free_frames == other_free_before); /* Пустые PT/PD/PDPT свернулись обратно в PMM */
    })), ::testing::ExitedWithCode(0), "");
}

// Ошибка PMM сохраняется при повторной инициализации.
TEST_F(VmmDeathTest, PmmNotReady) {
    ASSERT_EXIT((RunIsolated([&] {
        mock_pmm_status = PMM_NOT_INITIALIZED;
        EXPECT_EQ(vmm_init(), VMM_ERR_PMM_NOT_READY);
        // Восстановление PMM не отменяет сохранённый результат первой инициализации.
        mock_pmm_status = PMM_OK;
        EXPECT_EQ(vmm_init(), VMM_ERR_PMM_NOT_READY);
        EXPECT_EQ(vmm_get_kernel_space(), nullptr);
    })), ::testing::ExitedWithCode(0), "");
}

// Нулевое смещение HHDM отклоняется.
TEST_F(VmmDeathTest, MissingHhdm) {
    ASSERT_EXIT((RunIsolated([&] {
        mock_hhdm_offset = 0;
        EXPECT_EQ(vmm_init(), VMM_ERR_NO_HHDM);
    })), ::testing::ExitedWithCode(0), "");
}

// CR3 без физического адреса PML4 отклоняется.
TEST_F(VmmDeathTest, InvalidCr3) {
    ASSERT_EXIT((RunIsolated([&] {
        // После маскирования младших битов физический адрес PML4 равен нулю.
        mock_cr3 = 0x123;
        EXPECT_EQ(vmm_init(), VMM_ERR_INVALID_CR3);
    })), ::testing::ExitedWithCode(0), "");
}

// Младшие биты CR3 не входят в адрес PML4.
TEST_F(VmmDeathTest, Cr3FlagsMasked) {
    ASSERT_EXIT((RunIsolated([&] {
        const auto root = mock_cr3;
        // Биты PWT и PCD не должны попасть в адрес корневой таблицы.
        mock_cr3 |= 0x18;
        ASSERT_EQ(vmm_init(), VMM_OK);
        ASSERT_NE(vmm_get_kernel_space(), nullptr);
        EXPECT_EQ(vmm_get_kernel_space()->pml4_phys, root);
    })), ::testing::ExitedWithCode(0), "");
}

// Отказ на каждом уровне не оставляет выделенных таблиц.
TEST_F(VmmDeathTest, AllocationFailures) {
    ASSERT_EXIT((RunIsolated([&] {
        ASSERT_EQ(vmm_init(), VMM_OK);
        const auto free_before = mock_free_frames;
        // Последовательно моделируем отказ при выделении PDPT, PD и PT.
        for (uint64_t limit = 0; limit < 3; ++limit) {
            mock_alloc_calls = 0;
            mock_alloc_limit = limit;
            EXPECT_FALSE(vmm_map_page(nullptr, 0x400000, 0x9000, VMM_PAGE_WRITE));
            EXPECT_EQ(mock_free_frames, free_before);
            // Откат должен удалить ссылку из PML4 и не инвалидировать TLB.
            EXPECT_EQ(Table(mock_cr3)[0], 0U);
            EXPECT_EQ(mock_invlpg_calls, 0U);
        }
    })), ::testing::ExitedWithCode(0), "");
}

// Соседние страницы используют общие таблицы до последнего unmap.
TEST_F(VmmDeathTest, SharedTables) {
    ASSERT_EXIT((RunIsolated([&] {
        ASSERT_EQ(vmm_init(), VMM_OK);
        const auto free_before = mock_free_frames;
        // Две соседние страницы используют одну цепочку промежуточных таблиц.
        ASSERT_TRUE(vmm_map_page(nullptr, 0x400000, 0x9000, 0));
        ASSERT_TRUE(vmm_map_page(nullptr, 0x401000, 0xA000, 0));
        EXPECT_EQ(mock_free_frames, free_before - 3);
        // Удаление первой страницы не должно освободить ещё используемые таблицы.
        ASSERT_TRUE(vmm_unmap_page(nullptr, 0x400000));
        EXPECT_EQ(mock_free_frames, free_before - 3);
        uint64_t phys = 0;
        ASSERT_TRUE(vmm_virt_to_phys(nullptr, 0x401000, &phys, nullptr));
        EXPECT_EQ(phys, 0xA000U);
        // После удаления последней страницы все три таблицы возвращаются в PMM.
        ASSERT_TRUE(vmm_unmap_page(nullptr, 0x401000));
        EXPECT_EQ(mock_free_frames, free_before);
    })), ::testing::ExitedWithCode(0), "");
}

// Повторное отображение заменяет физический адрес без новых таблиц.
TEST_F(VmmDeathTest, Remap) {
    ASSERT_EXIT((RunIsolated([&] {
        ASSERT_EQ(vmm_init(), VMM_OK);
        ASSERT_TRUE(vmm_map_page(nullptr, 0x400000, 0x9000, VMM_PAGE_WRITE));
        const auto free_before = mock_free_frames;
        // Меняем адрес и права существующей страницы без расхода новых фреймов.
        ASSERT_TRUE(vmm_map_page(nullptr, 0x400000, 0xA000, VMM_PAGE_NX));
        uint64_t phys = 0, flags = 0;
        // Проверяем последний байт страницы и новые флаги доступа.
        ASSERT_TRUE(vmm_virt_to_phys(nullptr, 0x400FFF, &phys, &flags));
        EXPECT_EQ(phys, 0xAFFFU);
        EXPECT_EQ(flags, VMM_PAGE_PRESENT | VMM_PAGE_NX);
        EXPECT_EQ(mock_free_frames, free_before);
        EXPECT_EQ(mock_invlpg_calls, 2U);
    })), ::testing::ExitedWithCode(0), "");
}

// Оба выходных указателя трансляции могут быть нулевыми.
TEST_F(VmmDeathTest, OptionalOutputs) {
    ASSERT_EXIT((RunIsolated([&] {
        ASSERT_EQ(vmm_init(), VMM_OK);
        ASSERT_TRUE(vmm_map_page(nullptr, 0x400000, 0x9000, 0));
        // При нулевых выходных указателях проверяется только наличие отображения.
        EXPECT_TRUE(vmm_virt_to_phys(nullptr, 0x400000, nullptr, nullptr));
        EXPECT_FALSE(vmm_virt_to_phys(nullptr, 0x401000, nullptr, nullptr));
    })), ::testing::ExitedWithCode(0), "");
}

// Трансляция существующих страниц 1 GiB и 2 MiB.
TEST_F(VmmDeathTest, HugePages) {
    ASSERT_EXIT((RunIsolated([&] {
        ASSERT_EQ(vmm_init(), VMM_OK);
        // Вручную строим таблицы для больших страниц, не используя map_page.
        const auto pdpt = pmm_alloc_frame();
        const auto pd = pmm_alloc_frame();
        ASSERT_NE(pdpt, 0U);
        ASSERT_NE(pd, 0U);
        Table(mock_cr3)[0] = pdpt | VMM_PAGE_PRESENT;
        // Запись PDPT с PS отображает страницу 1 ГиБ с базы 0x80000000.
        Table(pdpt)[1] = 0x80000000ULL | VMM_PAGE_PRESENT | VMM_PAGE_HUGE;
        Table(pdpt)[0] = pd | VMM_PAGE_PRESENT;
        // Запись PD с PS отображает страницу 2 МиБ с базы 0x600000.
        Table(pd)[1] = 0x600000ULL | VMM_PAGE_PRESENT | VMM_PAGE_HUGE;
        uint64_t phys = 0, flags = 0;
        ASSERT_TRUE(vmm_virt_to_phys(nullptr, 0x40001234, &phys, &flags));
        EXPECT_EQ(phys, 0x80001234U);
        EXPECT_EQ(flags, VMM_PAGE_PRESENT | VMM_PAGE_HUGE);
        ASSERT_TRUE(vmm_virt_to_phys(nullptr, 0x201234, &phys, &flags));
        EXPECT_EQ(phys, 0x601234U);
        // Операции с обычными страницами не должны разрушать большие отображения.
        EXPECT_FALSE(vmm_map_page(nullptr, 0x200000, 0x9000, 0));
        EXPECT_FALSE(vmm_unmap_page(nullptr, 0x40000000));
    })), ::testing::ExitedWithCode(0), "");
}

// Флаг USER распространяется на все промежуточные таблицы.
TEST_F(VmmDeathTest, UserFlags) {
    ASSERT_EXIT((RunIsolated([&] {
        ASSERT_EQ(vmm_init(), VMM_OK);
        ASSERT_TRUE(vmm_map_page(nullptr, 0x400000, 0x9000, VMM_PAGE_USER));
        // Для адреса 0x400000 индексы PML4, PDPT, PD и PT равны 0, 0, 2 и 0.
        const auto e4 = Table(mock_cr3)[0];
        const auto e3 = Table(e4)[0];
        const auto e2 = Table(e3)[2];
        EXPECT_NE(e4 & VMM_PAGE_USER, 0U);
        EXPECT_NE(e3 & VMM_PAGE_USER, 0U);
        EXPECT_NE(e2 & VMM_PAGE_USER, 0U);
        EXPECT_NE(Table(e2)[0] & VMM_PAGE_USER, 0U);
    })), ::testing::ExitedWithCode(0), "");
}

// Физический адрес за пределами 52 бит отклоняется.
TEST_F(VmmDeathTest, InvalidPhysicalAddress) {
    ASSERT_EXIT((RunIsolated([&] {
        ASSERT_EQ(vmm_init(), VMM_OK);
        // Бит 52 находится за пределами поддерживаемого физического адреса.
        EXPECT_FALSE(vmm_map_page(nullptr, 0x400000, 1ULL << 52, 0));
    })), ::testing::ExitedWithCode(0), "");
}

// Проверяем диагностический вывод до и после инициализации.
TEST_F(VmmDeathTest, Summary) {
    ASSERT_EXIT((RunIsolated([&] {
        vmm_print_summary();
        EXPECT_NE(serial_output.find("[WARN] VMM:"), std::string::npos);
        ASSERT_EQ(vmm_init(), VMM_OK);
        // Очищаем предыдущую диагностику, чтобы проверять только новый вывод.
        serial_output.clear();
        vmm_print_summary();
        EXPECT_NE(serial_output.find("[OK] VMM: pml4="), std::string::npos);
    })), ::testing::ExitedWithCode(0), "");
}

// Прямой вызов invlpg передаёт адрес в mock.
TEST_F(VmmDeathTest, DirectInvalidation) {
    ASSERT_EXIT((RunIsolated([&] {
        vmm_invlpg(0x12345000);
        EXPECT_EQ(mock_invlpg_calls, 1U);
        EXPECT_EQ(mock_last_invlpg_addr, 0x12345000U);
    })), ::testing::ExitedWithCode(0), "");
}

// Создание, проверка верхней половины, переключение CR3 и удаление пространства.
TEST_F(VmmDeathTest, CreateSwitchAndDestroySpace) {
    ASSERT_EXIT((RunIsolated([&] {
        ASSERT_EQ(vmm_init(), VMM_OK);
        Table(mock_cr3)[256] = 0x55000ULL | VMM_PAGE_PRESENT | VMM_PAGE_WRITE;
        Table(mock_cr3)[511] = 0x66000ULL | VMM_PAGE_PRESENT | VMM_PAGE_WRITE;

        const uint64_t free_before = mock_free_frames;
        vmm_space_t user_space = {0ULL};
        ASSERT_TRUE(vmm_create_space(&user_space));
        ASSERT_NE(user_space.pml4_phys, 0U);
        ASSERT_NE(user_space.pml4_phys, mock_cr3);
        EXPECT_EQ(Table(user_space.pml4_phys)[0], 0U);
        EXPECT_EQ(Table(user_space.pml4_phys)[256], Table(mock_cr3)[256]);
        EXPECT_EQ(Table(user_space.pml4_phys)[511], Table(mock_cr3)[511]);

        const uint64_t user_frame = pmm_alloc_frame();
        ASSERT_NE(user_frame, 0U);
        ASSERT_TRUE(vmm_map_page(&user_space, 0x400000, user_frame,
                                 VMM_PAGE_WRITE | VMM_PAGE_USER));

        ASSERT_TRUE(vmm_switch_space(&user_space));
        EXPECT_EQ(mock_cr3, user_space.pml4_phys);
        EXPECT_EQ(mock_cr3_writes, 1U);
        ASSERT_TRUE(vmm_switch_space(&user_space));
        EXPECT_EQ(mock_cr3_writes, 1U);

        // Активное пространство и пространство ядра не должны уничтожаться.
        vmm_destroy_space(&user_space);
        EXPECT_NE(user_space.pml4_phys, 0U);
        vmm_destroy_space(vmm_get_kernel_space());
        EXPECT_NE(vmm_get_kernel_space()->pml4_phys, 0U);

        ASSERT_TRUE(vmm_switch_space(nullptr));
        EXPECT_EQ(mock_cr3, vmm_get_kernel_space()->pml4_phys);
        EXPECT_EQ(mock_cr3_writes, 2U);

        vmm_destroy_space(&user_space);
        EXPECT_EQ(user_space.pml4_phys, 0U);
        ASSERT_TRUE(pmm_free_frame(user_frame));
        EXPECT_EQ(mock_free_frames, free_before);
    })), ::testing::ExitedWithCode(0), "");
}

// Клонирование адресного пространства с копированием страниц и откатом при OOM.
TEST_F(VmmDeathTest, CloneSpaceAndOomRollback) {
    ASSERT_EXIT((RunIsolated([&] {
        ASSERT_EQ(vmm_init(), VMM_OK);
        vmm_space_t src = {0ULL};
        ASSERT_TRUE(vmm_create_space(&src));

        const uint64_t src_frame = pmm_alloc_frame();
        ASSERT_NE(src_frame, 0U);
        Table(src_frame)[0] = 0xCAFEBABE12345678ULL;
        ASSERT_TRUE(vmm_map_page(&src, 0x800000, src_frame, VMM_PAGE_WRITE | VMM_PAGE_USER));

        vmm_space_t dst = {0ULL};
        ASSERT_TRUE(vmm_clone_space(&src, &dst));
        ASSERT_NE(dst.pml4_phys, 0U);
        ASSERT_NE(dst.pml4_phys, src.pml4_phys);

        uint64_t dst_phys = 0ULL;
        uint64_t dst_flags = 0ULL;
        ASSERT_TRUE(vmm_virt_to_phys(&dst, 0x800000, &dst_phys, &dst_flags));
        EXPECT_NE(dst_phys, src_frame);
        EXPECT_EQ(dst_flags, VMM_PAGE_PRESENT | VMM_PAGE_WRITE | VMM_PAGE_USER);
        EXPECT_EQ(Table(dst_phys)[0], 0xCAFEBABE12345678ULL);

        // Изоляция: изменение копии не меняет оригинал.
        Table(dst_phys)[0] = 0x1122334455667788ULL;
        EXPECT_EQ(Table(src_frame)[0], 0xCAFEBABE12345678ULL);

        // Проверка отката при нехватке памяти (OOM посреди клонирования).
        const uint64_t free_before_oom = mock_free_frames;
        mock_alloc_limit = mock_alloc_calls + 2U;
        vmm_space_t failed_dst = {0ULL};
        EXPECT_FALSE(vmm_clone_space(&src, &failed_dst));
        EXPECT_EQ(failed_dst.pml4_phys, 0ULL);
        EXPECT_EQ(mock_free_frames, free_before_oom);
        mock_alloc_limit = UINT64_MAX;

        vmm_destroy_space(&dst);
        ASSERT_TRUE(pmm_free_frame(dst_phys));
        vmm_destroy_space(&src);
        ASSERT_TRUE(pmm_free_frame(src_frame));
    })), ::testing::ExitedWithCode(0), "");
}

} // namespace
