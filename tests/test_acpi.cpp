#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

extern "C" {
#include "arch/acpi.h"
#include "idt/idt.h"
#include "limine_reqs.h"
#include "mm/memmap.h"
}

// Имитируем физическую память и ответ загрузчика.

#define MOCK_MEMORY_SIZE 0x10000U

alignas(4096) static uint8_t mock_memory[MOCK_MEMORY_SIZE];
static uint64_t mock_hhdm_offset = 0U;
static memmap_status_t mock_memmap_status = MEMMAP_OK;
static struct limine_rsdp_response mock_rsdp_response;

extern "C" {
volatile struct limine_rsdp_request limine_rsdp_request;
}

extern "C" memmap_status_t memmap_get_status(void) {
    return mock_memmap_status;
}

extern "C" uint64_t memmap_get_hhdm_offset(void) {
    return mock_hhdm_offset;
}

static std::string serial_output;
extern "C" void serial_print(const char *str) {
    serial_output += str;
}

static void set_response_address(uint64_t physical_address) {
#if LIMINE_API_REVISION >= 1
    mock_rsdp_response.address = physical_address;
#else
    mock_rsdp_response.address = (void *)(uintptr_t)physical_address;
#endif
}

static void set_table_checksum(acpi_sdt_header_t *table, uint32_t length) {
    table->checksum = 0U;

    uint8_t sum = 0U;
    const uint8_t *bytes = (const uint8_t *)table;
    for (uint32_t i = 0U; i < length; ++i) {
        sum = (uint8_t)(sum + bytes[i]);
    }

    table->checksum = (uint8_t)(0U - sum);
}

static acpi_sdt_header_t *table_at(uint64_t physical_address) {
    return (acpi_sdt_header_t *)(mock_memory + physical_address);
}

static acpi_sdt_header_t *make_table(uint64_t physical_address, const char *signature,
                                     uint32_t length) {
    acpi_sdt_header_t *table = table_at(physical_address);
    memset(table, 0, length);
    memcpy(table->signature, signature, ACPI_TABLE_SIGNATURE_LENGTH);
    table->length = length;
    table->revision = 1U;
    return table;
}

static void setup_valid_tables(void) {
    memset(mock_memory, 0, sizeof(mock_memory));
    mock_hhdm_offset = (uint64_t)(uintptr_t)mock_memory;
    mock_memmap_status = MEMMAP_OK;
    set_response_address(0x1000ULL);
    limine_rsdp_request.response = &mock_rsdp_response;
    acpi_test_reset();

    acpi_sdt_header_t *fadt = make_table(0x2000ULL, ACPI_FADT_SIGNATURE, sizeof(acpi_fadt_t));
    acpi_fadt_t *fadt_data = (acpi_fadt_t *)fadt;
    fadt_data->sci_interrupt = 9U;
    fadt_data->pm_tmr_blk = 0x608U;
    set_table_checksum(fadt, fadt->length);

    acpi_sdt_header_t *madt = make_table(
        0x3000ULL, ACPI_MADT_SIGNATURE,
        (uint32_t)(sizeof(acpi_madt_t) + sizeof(acpi_madt_lapic_t) +
                   sizeof(acpi_madt_ioapic_t) + sizeof(acpi_madt_iso_t)));
    acpi_madt_t *madt_data = (acpi_madt_t *)madt;
    madt_data->lapic_address = 0xFEE00000U;
    madt_data->flags = 1U;

    uint8_t *entries = (uint8_t *)madt + sizeof(acpi_madt_t);
    size_t offset = 0U;

    acpi_madt_lapic_t lapic{};
    lapic.entry.type = ACPI_MADT_ENTRY_LAPIC;
    lapic.entry.length = sizeof(acpi_madt_lapic_t);
    lapic.acpi_processor_id = 0U;
    lapic.lapic_id = 0U;
    lapic.flags = 1U;
    memcpy(entries + offset, &lapic, sizeof(lapic));
    offset += sizeof(lapic);

    acpi_madt_ioapic_t ioapic{};
    ioapic.entry.type = ACPI_MADT_ENTRY_IOAPIC;
    ioapic.entry.length = sizeof(acpi_madt_ioapic_t);
    ioapic.ioapic_id = 0U;
    ioapic.reserved = 0U;
    ioapic.address = 0xFEC00000U;
    ioapic.gsi_base = 0U;
    memcpy(entries + offset, &ioapic, sizeof(ioapic));
    offset += sizeof(ioapic);

    acpi_madt_iso_t iso{};
    iso.entry.type = ACPI_MADT_ENTRY_ISO;
    iso.entry.length = sizeof(acpi_madt_iso_t);
    iso.bus = 0U;
    iso.source_irq = 0U;
    iso.gsi = 2U;
    iso.flags = 0U;
    memcpy(entries + offset, &iso, sizeof(iso));
    set_table_checksum(madt, madt->length);

    acpi_sdt_header_t *xsdt = make_table(0x4000ULL, "XSDT", 36U + 2U * sizeof(uint64_t));
    uint64_t xsdt_entries[2] = {0x2000ULL, 0x3000ULL};
    memcpy((uint8_t *)xsdt + ACPI_SDT_HEADER_SIZE, xsdt_entries, sizeof(xsdt_entries));
    set_table_checksum(xsdt, xsdt->length);

    acpi_sdt_header_t *rsdt = make_table(0x5000ULL, "RSDT", 36U + 2U * sizeof(uint32_t));
    uint32_t rsdt_entries[2] = {0x2000U, 0x3000U};
    memcpy((uint8_t *)rsdt + ACPI_SDT_HEADER_SIZE, rsdt_entries, sizeof(rsdt_entries));
    set_table_checksum(rsdt, rsdt->length);

    acpi_rsdp_t *rsdp = (acpi_rsdp_t *)(mock_memory + 0x1000U);
    memset(rsdp, 0, ACPI_RSDP_V2_SIZE);
    memcpy(rsdp->signature, ACPI_RSDP_SIGNATURE, sizeof(rsdp->signature));
    rsdp->revision = 2U;
    rsdp->length = ACPI_RSDP_V2_SIZE;
    rsdp->rsdt_address = 0x5000U;
    rsdp->xsdt_address = 0x4000ULL;

    rsdp->checksum = 0U;
    uint8_t sum = 0U;
    const uint8_t *rsdp_bytes = (const uint8_t *)rsdp;
    for (size_t i = 0U; i < ACPI_RSDP_V1_SIZE; ++i) {
        sum = (uint8_t)(sum + rsdp_bytes[i]);
    }
    rsdp->checksum = (uint8_t)(0U - sum);

    rsdp->extended_checksum = 0U;
    sum = 0U;
    for (size_t i = 0U; i < ACPI_RSDP_V2_SIZE; ++i) {
        sum = (uint8_t)(sum + rsdp_bytes[i]);
    }
    rsdp->extended_checksum = (uint8_t)(0U - sum);
}

class AcpiTest : public ::testing::Test {
protected:
    // Каждый тест получает независимый набор таблиц.
    void SetUp() override {
        setup_valid_tables();
        serial_output.clear();
    }
    void TearDown() override {
        acpi_test_reset();
        limine_rsdp_request.response = nullptr;
    }
};

// Проверка: состояние до инициализации.
TEST_F(AcpiTest, PreInit) {
    acpi_test_reset();
    ASSERT_EQ((acpi_get_status()), (ACPI_NOT_INITIALIZED));
    ASSERT_EQ((acpi_get_rsdp()), (nullptr));
    ASSERT_EQ((acpi_get_platform()), (nullptr));
    ASSERT_EQ((acpi_find_table(ACPI_MADT_SIGNATURE)), (nullptr));
    ASSERT_EQ((acpi_get_table_count()), (0U));
}

// Проверка: отсутствие карты памяти.
TEST_F(AcpiTest, NoMemmap) {
    mock_memmap_status = MEMMAP_NOT_INITIALIZED;
    ASSERT_EQ((acpi_init()), (ACPI_ERR_NO_MEMMAP));
    ASSERT_EQ((acpi_get_status()), (ACPI_NOT_INITIALIZED));
}

// Проверка: отсутствие RSDP.
TEST_F(AcpiTest, MissingRsdp) {
    limine_rsdp_request.response = nullptr;
    ASSERT_EQ((acpi_init()), (ACPI_ERR_NO_RSDP));
}

// Проверка: контрольная сумма и повторная попытка.
TEST_F(AcpiTest, BadRsdpChecksumAndRetry) {

    acpi_rsdp_t *rsdp = (acpi_rsdp_t *)(mock_memory + 0x1000U);
    uint8_t valid_checksum = rsdp->checksum;
    rsdp->checksum = (uint8_t)(valid_checksum ^ 0x5AU);

    ASSERT_EQ((acpi_init()), (ACPI_ERR_BAD_CHECKSUM));
    ASSERT_EQ((acpi_get_status()), (ACPI_NOT_INITIALIZED));

    rsdp->checksum = valid_checksum;
    ASSERT_EQ((acpi_init()), (ACPI_OK));
    ASSERT_EQ((acpi_get_status()), (ACPI_OK));
}

// Проверка: разбор XSDT и платформы.
TEST_F(AcpiTest, XsdtLookup) {
    ASSERT_EQ((acpi_init()), (ACPI_OK));
    ASSERT_TRUE(acpi_get_rsdp() != nullptr);
    ASSERT_TRUE(acpi_get_platform() != nullptr);
    ASSERT_EQ((acpi_get_table_count()), (2U));

    const acpi_platform_t *platform = acpi_get_platform();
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

    const acpi_sdt_header_t *madt = acpi_find_table(ACPI_MADT_SIGNATURE);
    const acpi_sdt_header_t *fadt = acpi_find_table(ACPI_FADT_SIGNATURE);
    ASSERT_TRUE(madt != nullptr);
    ASSERT_TRUE(fadt != nullptr);
    ASSERT_EQ((memcmp(madt->signature, ACPI_MADT_SIGNATURE, ACPI_TABLE_SIGNATURE_LENGTH)), (0));
    ASSERT_EQ((memcmp(fadt->signature, ACPI_FADT_SIGNATURE, ACPI_TABLE_SIGNATURE_LENGTH)), (0));
    ASSERT_EQ((acpi_find_table("DSDT")), (nullptr));

    acpi_print_summary();
    EXPECT_NE(serial_output.find("[OK] ACPI:"), std::string::npos);
}

// Проверка: повреждение таблицы.
TEST_F(AcpiTest, TableChecksumValidation) {
    ASSERT_EQ((acpi_init()), (ACPI_OK));

    acpi_sdt_header_t *fadt = table_at(0x2000ULL);
    fadt->checksum = (uint8_t)(fadt->checksum ^ 0x01U);
    ASSERT_EQ((acpi_find_table(ACPI_FADT_SIGNATURE)), (nullptr));
    ASSERT_TRUE(acpi_find_table(ACPI_MADT_SIGNATURE) != nullptr);
}

// Проверка: совместимость с RSDT.
TEST_F(AcpiTest, RsdtFallback) {

    acpi_rsdp_t *rsdp = (acpi_rsdp_t *)(mock_memory + 0x1000U);
    rsdp->revision = 0U;
    rsdp->length = 0U;
    rsdp->xsdt_address = 0ULL;
    rsdp->checksum = 0U;
    rsdp->extended_checksum = 0U;

    uint8_t sum = 0U;
    const uint8_t *rsdp_bytes = (const uint8_t *)rsdp;
    for (size_t i = 0U; i < ACPI_RSDP_V1_SIZE; ++i) {
        sum = (uint8_t)(sum + rsdp_bytes[i]);
    }
    rsdp->checksum = (uint8_t)(0U - sum);

    acpi_test_reset();
    ASSERT_EQ((acpi_init()), (ACPI_OK));
    ASSERT_TRUE(acpi_get_rsdp() != nullptr);
    ASSERT_TRUE(acpi_find_table(ACPI_MADT_SIGNATURE) != nullptr);
    ASSERT_TRUE(acpi_find_table(ACPI_FADT_SIGNATURE) != nullptr);
    ASSERT_EQ((acpi_get_table_count()), (2U));
}

// Проверка: отсутствие MADT.
TEST_F(AcpiTest, MissingMadt) {
    auto *table = table_at(0x3000ULL);
    memcpy(table->signature, "BAD!", ACPI_TABLE_SIGNATURE_LENGTH);
    set_table_checksum(table, table->length);
    ASSERT_EQ((acpi_init()), (ACPI_ERR_NO_MADT));
    ASSERT_EQ((acpi_get_status()), (ACPI_NOT_INITIALIZED));
}

// Проверка: отсутствие FADT.
TEST_F(AcpiTest, MissingFadt) {
    auto *table = table_at(0x2000ULL);
    memcpy(table->signature, "BAD!", ACPI_TABLE_SIGNATURE_LENGTH);
    set_table_checksum(table, table->length);
    ASSERT_EQ((acpi_init()), (ACPI_ERR_NO_FADT));
    ASSERT_EQ((acpi_get_status()), (ACPI_NOT_INITIALIZED));
}

// Проверка: переопределение адреса LAPIC.
TEST_F(AcpiTest, LapicOverride) {

    acpi_sdt_header_t *madt = table_at(0x3000ULL);
    const size_t override_offset = sizeof(acpi_madt_t) + sizeof(acpi_madt_lapic_t) +
                                   sizeof(acpi_madt_ioapic_t) + sizeof(acpi_madt_iso_t);
    acpi_madt_lapic_override_t override_entry{};
    override_entry.entry.type = ACPI_MADT_ENTRY_LAPIC_OVERRIDE;
    override_entry.entry.length = sizeof(acpi_madt_lapic_override_t);
    override_entry.reserved = 0U;
    override_entry.address = 0xFFFFFEE01000ULL;
    memcpy((uint8_t *)madt + override_offset, &override_entry, sizeof(override_entry));
    madt->length = (uint32_t)(override_offset + sizeof(override_entry));
    set_table_checksum(madt, madt->length);

    acpi_test_reset();
    ASSERT_EQ((acpi_init()), (ACPI_OK));
    ASSERT_NE(acpi_get_platform(), nullptr);
    ASSERT_EQ((+acpi_get_platform()->lapic_phys), (0xFFFFFEE01000ULL));
}

// Проверка расширенной контрольной суммы RSDP.
TEST_F(AcpiTest, ExtendedChecksum) {
    auto *rsdp = reinterpret_cast<acpi_rsdp_t *>(mock_memory + 0x1000U);
    rsdp->extended_checksum ^= 1U;
    EXPECT_EQ(acpi_init(), ACPI_ERR_BAD_CHECKSUM);
    EXPECT_EQ(acpi_get_status(), ACPI_NOT_INITIALIZED);
}

// Проверка отсутствия HHDM.
TEST_F(AcpiTest, MissingHhdm) {
    mock_hhdm_offset = 0;
    EXPECT_EQ(acpi_init(), ACPI_ERR_BAD_RSDP);
}

// Проверка повреждённой корневой таблицы.
TEST_F(AcpiTest, InvalidRootChecksum) {
    table_at(0x4000ULL)->checksum ^= 1U;
    EXPECT_EQ(acpi_init(), ACPI_ERR_NO_ROOT_TABLE);
}

// Проверка нулевой длины записи MADT при корректной контрольной сумме.
TEST_F(AcpiTest, InvalidMadtEntryLength) {
    auto *madt = table_at(0x3000ULL);
    auto *entry = reinterpret_cast<acpi_madt_entry_header_t *>(
        reinterpret_cast<uint8_t *>(madt) + sizeof(acpi_madt_t));
    entry->length = 0;
    set_table_checksum(madt, madt->length);
    EXPECT_EQ(acpi_init(), ACPI_ERR_BAD_MADT);
    EXPECT_EQ(acpi_get_platform(), nullptr);
}

// Проверка повторной инициализации и явного сброса.
TEST_F(AcpiTest, ResetAndReinitialize) {
    ASSERT_EQ(acpi_init(), ACPI_OK);
    limine_rsdp_request.response = nullptr;
    EXPECT_EQ(acpi_init(), ACPI_OK);
    acpi_test_reset();
    EXPECT_EQ(acpi_get_status(), ACPI_NOT_INITIALIZED);
    EXPECT_EQ(acpi_init(), ACPI_ERR_NO_RSDP);
}

// Проверка диагностического вывода до инициализации.
TEST_F(AcpiTest, SummaryBeforeInit) {
    acpi_print_summary();
    EXPECT_EQ(serial_output, "[WARN] ACPI: unavailable\n");
}
