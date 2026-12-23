#include <assert.h>
#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "arch/acpi.h"
#include "idt/idt.h"
#include "limine_reqs.h"
#include "mm/memmap.h"

#define MOCK_MEMORY_SIZE 0x10000U

alignas(4096) static uint8_t mock_memory[MOCK_MEMORY_SIZE];
static uint64_t mock_hhdm_offset = 0U;
static memmap_status_t mock_memmap_status = MEMMAP_OK;
static struct limine_rsdp_response mock_rsdp_response;

volatile struct limine_rsdp_request limine_rsdp_request;

memmap_status_t memmap_get_status(void) {
    return mock_memmap_status;
}

uint64_t memmap_get_hhdm_offset(void) {
    return mock_hhdm_offset;
}

void serial_print(const char *str) {
    (void)str;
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

    acpi_madt_lapic_t lapic = {
        .entry = {.type = ACPI_MADT_ENTRY_LAPIC, .length = sizeof(acpi_madt_lapic_t)},
        .acpi_processor_id = 0U,
        .lapic_id = 0U,
        .flags = 1U,
    };
    memcpy(entries + offset, &lapic, sizeof(lapic));
    offset += sizeof(lapic);

    acpi_madt_ioapic_t ioapic = {
        .entry = {.type = ACPI_MADT_ENTRY_IOAPIC, .length = sizeof(acpi_madt_ioapic_t)},
        .ioapic_id = 0U,
        .reserved = 0U,
        .address = 0xFEC00000U,
        .gsi_base = 0U,
    };
    memcpy(entries + offset, &ioapic, sizeof(ioapic));
    offset += sizeof(ioapic);

    acpi_madt_iso_t iso = {
        .entry = {.type = ACPI_MADT_ENTRY_ISO, .length = sizeof(acpi_madt_iso_t)},
        .bus = 0U,
        .source_irq = 0U,
        .gsi = 2U,
        .flags = 0U,
    };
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

static void test_pre_init(void) {
    acpi_test_reset();
    assert(acpi_get_status() == ACPI_NOT_INITIALIZED);
    assert(acpi_get_rsdp() == NULL);
    assert(acpi_get_platform() == NULL);
    assert(acpi_find_table(ACPI_MADT_SIGNATURE) == NULL);
    assert(acpi_get_table_count() == 0U);
}

static void test_no_memmap(void) {
    setup_valid_tables();
    mock_memmap_status = MEMMAP_NOT_INITIALIZED;
    assert(acpi_init() == ACPI_ERR_NO_MEMMAP);
    assert(acpi_get_status() == ACPI_NOT_INITIALIZED);
}

static void test_missing_rsdp(void) {
    setup_valid_tables();
    limine_rsdp_request.response = NULL;
    assert(acpi_init() == ACPI_ERR_NO_RSDP);
}

static void test_bad_rsdp_checksum_and_retry(void) {
    setup_valid_tables();

    acpi_rsdp_t *rsdp = (acpi_rsdp_t *)(mock_memory + 0x1000U);
    uint8_t valid_checksum = rsdp->checksum;
    rsdp->checksum = (uint8_t)(valid_checksum ^ 0x5AU);

    assert(acpi_init() == ACPI_ERR_BAD_CHECKSUM);
    assert(acpi_get_status() == ACPI_NOT_INITIALIZED);

    rsdp->checksum = valid_checksum;
    assert(acpi_init() == ACPI_OK);
    assert(acpi_get_status() == ACPI_OK);
}

static void test_xsdt_lookup(void) {
    setup_valid_tables();
    assert(acpi_init() == ACPI_OK);
    assert(acpi_get_rsdp() != NULL);
    assert(acpi_get_platform() != NULL);
    assert(acpi_get_table_count() == 2U);

    const acpi_platform_t *platform = acpi_get_platform();
    assert(platform->lapic_phys == 0xFEE00000ULL);
    assert(platform->lapic_count == 1U);
    assert(platform->ioapic_count == 1U);
    assert(platform->ioapics[0].address == 0xFEC00000U);
    assert(platform->ioapics[0].gsi_base == 0U);
    assert(platform->iso_count == 1U);
    assert(platform->isos[0].gsi == 2U);
    assert(platform->acpi_revision == 1U);
    assert(platform->sci_interrupt == 9U);
    assert(platform->pm_timer_phys == 0x608U);

    const acpi_sdt_header_t *madt = acpi_find_table(ACPI_MADT_SIGNATURE);
    const acpi_sdt_header_t *fadt = acpi_find_table(ACPI_FADT_SIGNATURE);
    assert(madt != NULL);
    assert(fadt != NULL);
    assert(memcmp(madt->signature, ACPI_MADT_SIGNATURE, ACPI_TABLE_SIGNATURE_LENGTH) == 0);
    assert(memcmp(fadt->signature, ACPI_FADT_SIGNATURE, ACPI_TABLE_SIGNATURE_LENGTH) == 0);
    assert(acpi_find_table("DSDT") == NULL);

    acpi_print_summary();
}

static void test_table_checksum_validation(void) {
    setup_valid_tables();
    assert(acpi_init() == ACPI_OK);

    acpi_sdt_header_t *fadt = table_at(0x2000ULL);
    fadt->checksum = (uint8_t)(fadt->checksum ^ 0x01U);
    assert(acpi_find_table(ACPI_FADT_SIGNATURE) == NULL);
    assert(acpi_find_table(ACPI_MADT_SIGNATURE) != NULL);
}

static void test_rsdt_fallback(void) {
    setup_valid_tables();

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
    assert(acpi_init() == ACPI_OK);
    assert(acpi_get_rsdp() != NULL);
    assert(acpi_find_table(ACPI_MADT_SIGNATURE) != NULL);
    assert(acpi_find_table(ACPI_FADT_SIGNATURE) != NULL);
    assert(acpi_get_table_count() == 2U);
}

static void test_missing_madt(void) {
    setup_valid_tables();
    memcpy(table_at(0x3000ULL)->signature, "BAD!", ACPI_TABLE_SIGNATURE_LENGTH);
    assert(acpi_init() == ACPI_ERR_NO_MADT);
    assert(acpi_get_status() == ACPI_NOT_INITIALIZED);
}

static void test_missing_fadt(void) {
    setup_valid_tables();
    memcpy(table_at(0x2000ULL)->signature, "BAD!", ACPI_TABLE_SIGNATURE_LENGTH);
    assert(acpi_init() == ACPI_ERR_NO_FADT);
    assert(acpi_get_status() == ACPI_NOT_INITIALIZED);
}

static void test_lapic_override(void) {
    setup_valid_tables();

    acpi_sdt_header_t *madt = table_at(0x3000ULL);
    const size_t override_offset = sizeof(acpi_madt_t) + sizeof(acpi_madt_lapic_t) +
                                   sizeof(acpi_madt_ioapic_t) + sizeof(acpi_madt_iso_t);
    acpi_madt_lapic_override_t override = {
        .entry = {.type = ACPI_MADT_ENTRY_LAPIC_OVERRIDE,
                  .length = sizeof(acpi_madt_lapic_override_t)},
        .reserved = 0U,
        .address = 0xFFFFFEE01000ULL,
    };
    memcpy((uint8_t *)madt + override_offset, &override, sizeof(override));
    madt->length = (uint32_t)(override_offset + sizeof(override));
    set_table_checksum(madt, madt->length);

    acpi_test_reset();
    assert(acpi_init() == ACPI_OK);
    assert(acpi_get_platform()->lapic_phys == 0xFFFFFEE01000ULL);
}

int main(void) {
    test_pre_init();
    test_no_memmap();
    test_missing_rsdp();
    test_bad_rsdp_checksum_and_retry();
    test_xsdt_lookup();
    test_table_checksum_validation();
    test_rsdt_fallback();
    test_missing_madt();
    test_missing_fadt();
    test_lapic_override();

    printf("[PASS] All ACPI unit tests passed!\n");
    return 0;
}
