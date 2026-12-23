/**
 * @file test_acpi.cpp
 * @brief Модульные host-тесты парсера таблиц ACPI (`src/arch/acpi.c`) на базе GoogleTest.
 *
 * @details
 * Зачем нужен этот файл:
 *   Проверяет корректность разбора таблиц RSDP, RSDT/XSDT, MADT и FADT, валидацию
 *   контрольных сумм и устойчивость к битым/усечённым таблицам без запуска QEMU.
 *
 * Как устроены моки (заглушки):
 *   - Физическая память эмулируется выровненным массивом `mock_memory[64 KiB]`.
 *   - `memmap_get_hhdm_offset()` возвращает виртуальный адрес этого массива, имитируя HHDM.
 *   - `limine_rsdp_request` и `memmap_get_status()` подменяются для моделирования разных
 *     версий ACPI (v1/v2) и сценариев ошибок.
 */

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

// Заголовки ядра используют C ABI; сохраняем его при компиляции тестов на C++.
extern "C" {
#include "arch/acpi.h"
#include "idt/idt.h"
#include "limine_reqs.h"
#include "mm/memmap.h"
}

// Имитируем физическую память и ответ загрузчика.

// 64 КиБ достаточно для размещения всех тестовых таблиц по отдельным страницам.
#define MOCK_MEMORY_SIZE 0x10000U

// Выравнивание имитирует начало физической страницы размером 4 КиБ.
alignas(4096) static uint8_t mock_memory[MOCK_MEMORY_SIZE];
// Смещение HHDM преобразует тестовый физический адрес в адрес внутри массива.
static uint64_t mock_hhdm_offset = 0U;
// Состояние карты памяти можно менять для моделирования ошибок инициализации.
static memmap_status_t mock_memmap_status = MEMMAP_OK;
// Ответ загрузчика содержит физический адрес структуры RSDP.
static struct limine_rsdp_response mock_rsdp_response;

// Подменяем глобальный запрос Limine, не подключая код загрузки ядра.
extern "C" {
volatile struct limine_rsdp_request limine_rsdp_request;
}

// Возвращаем заданное тестом состояние вместо обращения к реальной карте памяти.
extern "C" memmap_status_t memmap_get_status(void) {
    return mock_memmap_status;
}

// Подменяем получение смещения прямого отображения физической памяти.
extern "C" uint64_t memmap_get_hhdm_offset(void) {
    return mock_hhdm_offset;
}

// Накапливаем диагностические сообщения без обращения к аппаратному UART.
static std::string serial_output;
extern "C" void serial_print(const char *str) {
    serial_output += str;
}

// Учитываем различие типа адреса RSDP между версиями API Limine.
static void set_response_address(uint64_t physical_address) {
#if LIMINE_API_REVISION >= 1
    mock_rsdp_response.address = physical_address;
#else
    mock_rsdp_response.address = (void *)(uintptr_t)physical_address;
#endif
}

// Формируем контрольную сумму SDT: сумма всех байтов должна быть нулевой по модулю 256.
static void set_table_checksum(acpi_sdt_header_t *table, uint32_t length) {
    // Обнуляем старую сумму, чтобы она не влияла на новый результат.
    table->checksum = 0U;

    uint8_t sum = 0U;
    const uint8_t *bytes = (const uint8_t *)table;
    for (uint32_t i = 0U; i < length; ++i) {
        sum = (uint8_t)(sum + bytes[i]);
    }

    // Дополнение до нуля компенсирует сумму остальных байтов таблицы.
    table->checksum = (uint8_t)(0U - sum);
}

// В тестовой модели физический адрес является смещением внутри mock_memory.
static acpi_sdt_header_t *table_at(uint64_t physical_address) {
    return (acpi_sdt_header_t *)(mock_memory + physical_address);
}

// Создаём общий заголовок SDT; полезная нагрузка заполняется вызывающим кодом.
static acpi_sdt_header_t *make_table(uint64_t physical_address, const char *signature,
                                     uint32_t length) {
    acpi_sdt_header_t *table = table_at(physical_address);
    memset(table, 0, length);
    memcpy(table->signature, signature, ACPI_TABLE_SIGNATURE_LENGTH);
    table->length = length;
    table->revision = 1U;
    return table;
}

// Формируем согласованный набор таблиц ACPI для каждого тестового сценария.
static void setup_valid_tables(void) {
    // Удаляем данные предыдущего теста и восстанавливаем корректное окружение.
    memset(mock_memory, 0, sizeof(mock_memory));
    mock_hhdm_offset = (uint64_t)(uintptr_t)mock_memory;
    mock_memmap_status = MEMMAP_OK;
    // RSDP располагается по физическому адресу 0x1000.
    set_response_address(0x1000ULL);
    limine_rsdp_request.response = &mock_rsdp_response;
    acpi_test_reset();

    // FADT содержит параметры SCI и блока таймера управления питанием.
    acpi_sdt_header_t *fadt = make_table(0x2000ULL, ACPI_FADT_SIGNATURE, sizeof(acpi_fadt_t));
    acpi_fadt_t *fadt_data = (acpi_fadt_t *)fadt;
    fadt_data->sci_interrupt = 9U;
    fadt_data->pm_tmr_blk = 0x608U;
    set_table_checksum(fadt, fadt->length);

    // MADT состоит из фиксированного заголовка и трёх записей переменной длины.
    acpi_sdt_header_t *madt = make_table(
        0x3000ULL, ACPI_MADT_SIGNATURE,
        (uint32_t)(sizeof(acpi_madt_t) + sizeof(acpi_madt_lapic_t) +
                   sizeof(acpi_madt_ioapic_t) + sizeof(acpi_madt_iso_t)));
    acpi_madt_t *madt_data = (acpi_madt_t *)madt;
    madt_data->lapic_address = 0xFEE00000U;
    madt_data->flags = 1U;

    // Записи MADT размещаются последовательно сразу после фиксированной части.
    uint8_t *entries = (uint8_t *)madt + sizeof(acpi_madt_t);
    size_t offset = 0U;

    // Описываем один включённый локальный APIC процессора.
    acpi_madt_lapic_t lapic{};
    lapic.entry.type = ACPI_MADT_ENTRY_LAPIC;
    lapic.entry.length = sizeof(acpi_madt_lapic_t);
    lapic.acpi_processor_id = 0U;
    lapic.lapic_id = 0U;
    lapic.flags = 1U;
    memcpy(entries + offset, &lapic, sizeof(lapic));
    offset += sizeof(lapic);

    // Описываем контроллер I/O APIC с базовым глобальным прерыванием GSI 0.
    acpi_madt_ioapic_t ioapic{};
    ioapic.entry.type = ACPI_MADT_ENTRY_IOAPIC;
    ioapic.entry.length = sizeof(acpi_madt_ioapic_t);
    ioapic.ioapic_id = 0U;
    ioapic.reserved = 0U;
    ioapic.address = 0xFEC00000U;
    ioapic.gsi_base = 0U;
    memcpy(entries + offset, &ioapic, sizeof(ioapic));
    offset += sizeof(ioapic);

    // Переопределяем источник IRQ0: он соответствует глобальному прерыванию GSI 2.
    acpi_madt_iso_t iso{};
    iso.entry.type = ACPI_MADT_ENTRY_ISO;
    iso.entry.length = sizeof(acpi_madt_iso_t);
    iso.bus = 0U;
    iso.source_irq = 0U;
    iso.gsi = 2U;
    iso.flags = 0U;
    memcpy(entries + offset, &iso, sizeof(iso));
    // Контрольную сумму вычисляем после заполнения всех записей MADT.
    set_table_checksum(madt, madt->length);

    // XSDT содержит 64-битные физические адреса FADT и MADT.
    acpi_sdt_header_t *xsdt = make_table(0x4000ULL, "XSDT", 36U + 2U * sizeof(uint64_t));
    uint64_t xsdt_entries[2] = {0x2000ULL, 0x3000ULL};
    memcpy((uint8_t *)xsdt + ACPI_SDT_HEADER_SIZE, xsdt_entries, sizeof(xsdt_entries));
    set_table_checksum(xsdt, xsdt->length);

    // RSDT содержит те же адреса в 32-битном формате для совместимости с ACPI 1.0.
    acpi_sdt_header_t *rsdt = make_table(0x5000ULL, "RSDT", 36U + 2U * sizeof(uint32_t));
    uint32_t rsdt_entries[2] = {0x2000U, 0x3000U};
    memcpy((uint8_t *)rsdt + ACPI_SDT_HEADER_SIZE, rsdt_entries, sizeof(rsdt_entries));
    set_table_checksum(rsdt, rsdt->length);

    // RSDP версии 2 указывает на обе корневые таблицы.
    acpi_rsdp_t *rsdp = (acpi_rsdp_t *)(mock_memory + 0x1000U);
    memset(rsdp, 0, ACPI_RSDP_V2_SIZE);
    memcpy(rsdp->signature, ACPI_RSDP_SIGNATURE, sizeof(rsdp->signature));
    rsdp->revision = 2U;
    rsdp->length = ACPI_RSDP_V2_SIZE;
    rsdp->rsdt_address = 0x5000U;
    rsdp->xsdt_address = 0x4000ULL;

    // Базовая контрольная сумма охватывает первые 20 байтов RSDP.
    rsdp->checksum = 0U;
    uint8_t sum = 0U;
    const uint8_t *rsdp_bytes = (const uint8_t *)rsdp;
    for (size_t i = 0U; i < ACPI_RSDP_V1_SIZE; ++i) {
        sum = (uint8_t)(sum + rsdp_bytes[i]);
    }
    rsdp->checksum = (uint8_t)(0U - sum);

    // Расширенная сумма охватывает всю структуру RSDP версии 2.
    rsdp->extended_checksum = 0U;
    sum = 0U;
    for (size_t i = 0U; i < ACPI_RSDP_V2_SIZE; ++i) {
        sum = (uint8_t)(sum + rsdp_bytes[i]);
    }
    rsdp->extended_checksum = (uint8_t)(0U - sum);
}

// Фикстура обеспечивает независимость тестов от порядка их запуска.
class AcpiTest : public ::testing::Test {
protected:
    // Каждый тест получает независимый набор таблиц.
    void SetUp() override {
        setup_valid_tables();
        serial_output.clear();
    }
    // После теста очищаем состояние модуля и отвязываем ответ загрузчика.
    void TearDown() override {
        acpi_test_reset();
        limine_rsdp_request.response = nullptr;
    }
};

// Проверка: состояние до инициализации.
TEST_F(AcpiTest, PreInit) {
    // До успешной инициализации публичный API не должен возвращать таблицы.
    acpi_test_reset();
    ASSERT_EQ((acpi_get_status()), (ACPI_NOT_INITIALIZED));
    ASSERT_EQ((acpi_get_rsdp()), (nullptr));
    ASSERT_EQ((acpi_get_platform()), (nullptr));
    ASSERT_EQ((acpi_find_table(ACPI_MADT_SIGNATURE)), (nullptr));
    ASSERT_EQ((acpi_get_table_count()), (0U));
}

// Проверка: отсутствие карты памяти.
TEST_F(AcpiTest, NoMemmap) {
    // Даже корректные таблицы недоступны без готовой карты памяти.
    mock_memmap_status = MEMMAP_NOT_INITIALIZED;
    ASSERT_EQ((acpi_init()), (ACPI_ERR_NO_MEMMAP));
    ASSERT_EQ((acpi_get_status()), (ACPI_NOT_INITIALIZED));
}

// Проверка: отсутствие RSDP.
TEST_F(AcpiTest, MissingRsdp) {
    // Имитируем отсутствие ответа загрузчика на запрос RSDP.
    limine_rsdp_request.response = nullptr;
    ASSERT_EQ((acpi_init()), (ACPI_ERR_NO_RSDP));
}

// Проверка: контрольная сумма и повторная попытка.
TEST_F(AcpiTest, BadRsdpChecksumAndRetry) {

    // Сохраняем исходную сумму, чтобы затем восстановить корректный RSDP.
    acpi_rsdp_t *rsdp = (acpi_rsdp_t *)(mock_memory + 0x1000U);
    uint8_t valid_checksum = rsdp->checksum;
    rsdp->checksum = (uint8_t)(valid_checksum ^ 0x5AU);

    // Ошибка не должна переводить модуль в состояние ACPI_OK.
    ASSERT_EQ((acpi_init()), (ACPI_ERR_BAD_CHECKSUM));
    ASSERT_EQ((acpi_get_status()), (ACPI_NOT_INITIALIZED));

    // Повторная попытка после исправления данных должна завершиться успешно.
    rsdp->checksum = valid_checksum;
    ASSERT_EQ((acpi_init()), (ACPI_OK));
    ASSERT_EQ((acpi_get_status()), (ACPI_OK));
}

// Проверка: разбор XSDT и платформы.
TEST_F(AcpiTest, XsdtLookup) {
    // Проверяем успешную инициализацию и количество записей корневой таблицы.
    ASSERT_EQ((acpi_init()), (ACPI_OK));
    ASSERT_TRUE(acpi_get_rsdp() != nullptr);
    ASSERT_TRUE(acpi_get_platform() != nullptr);
    ASSERT_EQ((acpi_get_table_count()), (2U));

    // Сверяем извлечённые параметры контроллеров и FADT с тестовыми данными.
    const acpi_platform_t *platform = acpi_get_platform();
    // Унарный плюс передаёт значение поля, а не ссылку на потенциально packed-поле.
    ASSERT_EQ((+platform->lapic_phys), (0xFEE00000ULL));
    ASSERT_EQ((+platform->lapic_count), (1U));
    ASSERT_EQ((+platform->ioapic_count), (1U));
    ASSERT_EQ((+platform->ioapics[0].address), (0xFEC00000U));
    ASSERT_EQ((+platform->ioapics[0].gsi_base), (0U));
    ASSERT_EQ((+platform->iso_count), (1U));
    ASSERT_EQ((+platform->isos[0].gsi), (2U));
    ASSERT_EQ((+platform->acpi_revision), (1U));
    ASSERT_EQ((+platform->sci_interrupt), (9U));
    ASSERT_EQ((+platform->pm_timer_phys), (0x608U));

    // Проверяем поиск таблиц по четырёхбайтовым сигнатурам.
    const acpi_sdt_header_t *madt = acpi_find_table(ACPI_MADT_SIGNATURE);
    const acpi_sdt_header_t *fadt = acpi_find_table(ACPI_FADT_SIGNATURE);
    ASSERT_TRUE(madt != nullptr);
    ASSERT_TRUE(fadt != nullptr);
    ASSERT_EQ((memcmp(madt->signature, ACPI_MADT_SIGNATURE, ACPI_TABLE_SIGNATURE_LENGTH)), (0));
    ASSERT_EQ((memcmp(fadt->signature, ACPI_FADT_SIGNATURE, ACPI_TABLE_SIGNATURE_LENGTH)), (0));
    // DSDT отсутствует в подготовленном наборе корневых записей.
    ASSERT_EQ((acpi_find_table("DSDT")), (nullptr));

    // Проверяем, что сводка сообщает об успешной инициализации.
    acpi_print_summary();
    EXPECT_NE(serial_output.find("[OK] ACPI:"), std::string::npos);
}

// Проверка: повреждение таблицы.
TEST_F(AcpiTest, TableChecksumValidation) {
    ASSERT_EQ((acpi_init()), (ACPI_OK));

    // Повреждаем только FADT после успешной инициализации.
    acpi_sdt_header_t *fadt = table_at(0x2000ULL);
    fadt->checksum = (uint8_t)(fadt->checksum ^ 0x01U);
    // Поиск должен отклонить повреждённую таблицу, сохранив доступ к MADT.
    ASSERT_EQ((acpi_find_table(ACPI_FADT_SIGNATURE)), (nullptr));
    ASSERT_TRUE(acpi_find_table(ACPI_MADT_SIGNATURE) != nullptr);
}

// Проверка: совместимость с RSDT.
TEST_F(AcpiTest, RsdtFallback) {

    // Переводим RSDP в формат ACPI 1.0 без XSDT.
    acpi_rsdp_t *rsdp = (acpi_rsdp_t *)(mock_memory + 0x1000U);
    rsdp->revision = 0U;
    rsdp->length = 0U;
    rsdp->xsdt_address = 0ULL;
    rsdp->checksum = 0U;
    rsdp->extended_checksum = 0U;

    // Пересчитываем только базовую контрольную сумму старого формата.
    uint8_t sum = 0U;
    const uint8_t *rsdp_bytes = (const uint8_t *)rsdp;
    for (size_t i = 0U; i < ACPI_RSDP_V1_SIZE; ++i) {
        sum = (uint8_t)(sum + rsdp_bytes[i]);
    }
    rsdp->checksum = (uint8_t)(0U - sum);

    // Проверяем, что модуль успешно использует 32-битные записи RSDT.
    acpi_test_reset();
    ASSERT_EQ((acpi_init()), (ACPI_OK));
    ASSERT_TRUE(acpi_get_rsdp() != nullptr);
    ASSERT_TRUE(acpi_find_table(ACPI_MADT_SIGNATURE) != nullptr);
    ASSERT_TRUE(acpi_find_table(ACPI_FADT_SIGNATURE) != nullptr);
    ASSERT_EQ((acpi_get_table_count()), (2U));
}

// Проверка: отсутствие MADT.
TEST_F(AcpiTest, MissingMadt) {
    // Меняем сигнатуру MADT, сохраняя структурную корректность таблицы.
    auto *table = table_at(0x3000ULL);
    memcpy(table->signature, "BAD!", ACPI_TABLE_SIGNATURE_LENGTH);
    // Пересчёт суммы исключает ошибку контрольной суммы как причину отказа.
    set_table_checksum(table, table->length);
    ASSERT_EQ((acpi_init()), (ACPI_ERR_NO_MADT));
    ASSERT_EQ((acpi_get_status()), (ACPI_NOT_INITIALIZED));
}

// Проверка: отсутствие FADT.
TEST_F(AcpiTest, MissingFadt) {
    // Аналогично исключаем FADT из поиска по требуемой сигнатуре.
    auto *table = table_at(0x2000ULL);
    memcpy(table->signature, "BAD!", ACPI_TABLE_SIGNATURE_LENGTH);
    set_table_checksum(table, table->length);
    ASSERT_EQ((acpi_init()), (ACPI_ERR_NO_FADT));
    ASSERT_EQ((acpi_get_status()), (ACPI_NOT_INITIALIZED));
}

// Проверка: переопределение адреса LAPIC.
TEST_F(AcpiTest, LapicOverride) {

    // Добавляем запись переопределения после существующих записей MADT.
    acpi_sdt_header_t *madt = table_at(0x3000ULL);
    const size_t override_offset = sizeof(acpi_madt_t) + sizeof(acpi_madt_lapic_t) +
                                   sizeof(acpi_madt_ioapic_t) + sizeof(acpi_madt_iso_t);
    // Новый 64-битный адрес проверяет отсутствие усечения до 32 бит.
    acpi_madt_lapic_override_t override_entry{};
    override_entry.entry.type = ACPI_MADT_ENTRY_LAPIC_OVERRIDE;
    override_entry.entry.length = sizeof(acpi_madt_lapic_override_t);
    override_entry.reserved = 0U;
    override_entry.address = 0xFFFFFEE01000ULL;
    // Расширяем таблицу и обновляем её контрольную сумму.
    memcpy((uint8_t *)madt + override_offset, &override_entry, sizeof(override_entry));
    madt->length = (uint32_t)(override_offset + sizeof(override_entry));
    set_table_checksum(madt, madt->length);

    // После разбора MADT адрес из записи Override должен заменить исходный.
    acpi_test_reset();
    ASSERT_EQ((acpi_init()), (ACPI_OK));
    ASSERT_NE(acpi_get_platform(), nullptr);
    ASSERT_EQ((+acpi_get_platform()->lapic_phys), (0xFFFFFEE01000ULL));
}

// Проверка расширенной контрольной суммы RSDP.
TEST_F(AcpiTest, ExtendedChecksum) {
    // Повреждаем только расширенную сумму, не затрагивая первые 20 байтов.
    auto *rsdp = reinterpret_cast<acpi_rsdp_t *>(mock_memory + 0x1000U);
    rsdp->extended_checksum ^= 1U;
    EXPECT_EQ(acpi_init(), ACPI_ERR_BAD_CHECKSUM);
    EXPECT_EQ(acpi_get_status(), ACPI_NOT_INITIALIZED);
}

// Проверка отсутствия HHDM.
TEST_F(AcpiTest, MissingHhdm) {
    // Без HHDM физический адрес RSDP невозможно преобразовать в указатель.
    mock_hhdm_offset = 0;
    EXPECT_EQ(acpi_init(), ACPI_ERR_BAD_RSDP);
}

// Проверка повреждённой корневой таблицы.
TEST_F(AcpiTest, InvalidRootChecksum) {
    // Нарушаем сумму выбранной XSDT, оставляя остальные таблицы корректными.
    table_at(0x4000ULL)->checksum ^= 1U;
    EXPECT_EQ(acpi_init(), ACPI_ERR_NO_ROOT_TABLE);
}

// Проверка нулевой длины записи MADT при корректной контрольной сумме.
TEST_F(AcpiTest, InvalidMadtEntryLength) {
    // Находим первую запись сразу после фиксированной части MADT.
    auto *madt = table_at(0x3000ULL);
    auto *entry = reinterpret_cast<acpi_madt_entry_header_t *>(
        reinterpret_cast<uint8_t *>(madt) + sizeof(acpi_madt_t));
    // Нулевая длина недопустима: парсер не сможет перейти к следующей записи.
    entry->length = 0;
    // Сохраняем корректную сумму, чтобы проверить именно разбор длины записи.
    set_table_checksum(madt, madt->length);
    EXPECT_EQ(acpi_init(), ACPI_ERR_BAD_MADT);
    EXPECT_EQ(acpi_get_platform(), nullptr);
}

// Проверка повторной инициализации и явного сброса.
TEST_F(AcpiTest, ResetAndReinitialize) {
    // Первый вызов сохраняет успешное состояние модуля.
    ASSERT_EQ(acpi_init(), ACPI_OK);
    // Удаляем ответ Limine: повторный вызов должен использовать сохранённое состояние.
    limine_rsdp_request.response = nullptr;
    EXPECT_EQ(acpi_init(), ACPI_OK);
    // Явный сброс заставляет модуль заново проверять наличие RSDP.
    acpi_test_reset();
    EXPECT_EQ(acpi_get_status(), ACPI_NOT_INITIALIZED);
    EXPECT_EQ(acpi_init(), ACPI_ERR_NO_RSDP);
}

// Проверка диагностического вывода до инициализации.
TEST_F(AcpiTest, SummaryBeforeInit) {
    // До инициализации сводка должна сообщать о недоступности ACPI.
    acpi_print_summary();
    EXPECT_EQ(serial_output, "[WARN] ACPI: unavailable\n");
}
