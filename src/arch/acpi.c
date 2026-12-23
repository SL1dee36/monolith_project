/**
 * @file acpi.c
 * @brief Реализация парсера таблиц ACPI (RSDP, RSDT/XSDT, MADT, FADT).
 *
 * @details
 * Зачем нужен этот файл:
 *   Реализует безопасное чтение и проверку таблиц ACPI, предоставленных прошивкой через
 *   загрузчик Limine, чтобы ядро могло узнать топологию контроллеров прерываний (LAPIC,
 *   I/O APIC, переназначения ISO) и адрес аппаратного PM-таймера.
 *
 * Как это работает:
 *   1. `acpi_init()` забирает адрес RSDP из `limine_rsdp_request`, проверяет сигнатуру
 *      `"RSD PTR "` и контрольную сумму (сумма всех байтов таблицы по модулю 256 должна
 *      быть равна 0 — это гарантирует, что таблица в памяти не повреждена).
 *   2. Поскольку в Limine base revision 3 области памяти ACPI не всегда автоматически
 *      отображены в HHDM, функция `acpi_phys_to_virt()` переводит физический адрес таблицы
 *      в виртуальный через HHDM и при необходимости домаппивает страницу через `vmm_map_page()`.
 *   3. `acpi_get_root_table()` выбирает XSDT (если ревизия >= 2 и адрес не нулевой) или
 *      RSDT, проверяет её сигнатуру и контрольную сумму.
 *   4. `acpi_find_table_in_root()` перебирает массив указателей в корневой таблице и ищет
 *      нужную таблицу по 4-байтной сигнатуре (`"FACP"` для FADT, `"APIC"` для MADT).
 *   5. `acpi_parse_fadt()` и `acpi_parse_madt()` извлекают поля в структуру `acpi_platform_t`,
 *      проверяя длины записей во избежание выхода за границы буфера или бесконечного цикла.
 *
 * Словарь терминов для разработчика:
 *   - **Контрольная сумма (Checksum)**: простейший способ проверки целостности данных —
 *     сумма всех байт структуры `uint8_t` должна давать `0`.
 *   - **HHDM + VMM**: таблицы ACPI лежат по физическим адресам, но ядро работает при
 *     включённой виртуальной памяти (paging). Чтобы прочитать байты по физическому адресу,
 *     их нужно спроецировать в виртуальное адресное пространство.
 *   - **LAPIC / I/O APIC / FADT / MADT / ISO**: см. подробное описание в `include/arch/acpi.h`.
 */

#include "arch/acpi.h"

#include "idt/idt.h"
#include "lib/conv.h"
#include "lib/string.h"
#include "limine_reqs.h"
#include "mm/memmap.h"
#include "mm/vmm.h"

static acpi_status_t acpi_status = ACPI_NOT_INITIALIZED;
static const acpi_rsdp_t *acpi_rsdp = NULL;
static const acpi_sdt_header_t *acpi_root_table = NULL;
static bool acpi_root_is_xsdt = false;
static acpi_platform_t acpi_platform = {0};

static bool add_u64_overflow(uint64_t a, uint64_t b, uint64_t *out) {
    if (b > UINT64_MAX - a) {
        return true;
    }

    *out = a + b;
    return false;
}

static const void *acpi_phys_to_virt(uint64_t phys_addr) {
    uint64_t hhdm = memmap_get_hhdm_offset();
    uint64_t virt = 0ULL;

    if (hhdm == 0ULL || add_u64_overflow(hhdm, phys_addr, &virt)) {
        return NULL;
    }

#ifndef MONOLITH_HOST_TEST
    // Limine base rev 3 не включает ACPI регионы в HHDM
    if (vmm_get_status() != VMM_OK ||
        !vmm_map_page(NULL, virt & ~0xFFFULL, phys_addr & ~0xFFFULL, VMM_PAGE_WRITE)) {
        return NULL;
    }
#endif

    return (const void *)(uintptr_t)virt;
}

static uint8_t acpi_checksum(const void *data, size_t length) {
    const uint8_t *bytes = data;
    uint8_t sum = 0U;

    for (size_t i = 0U; i < length; ++i) {
        sum = (uint8_t)(sum + bytes[i]);
    }

    return sum;
}

static bool acpi_table_valid(const acpi_sdt_header_t *table) {
    if (table == NULL) {
        return false;
    }

    if (table->length < ACPI_SDT_HEADER_SIZE || table->length > ACPI_TABLE_MAX_LENGTH) {
        return false;
    }

    return acpi_checksum(table, (size_t)table->length) == 0U;
}

static bool acpi_signature_equal(const char *first, const char *second) {
    return kmemcmp(first, second, ACPI_TABLE_SIGNATURE_LENGTH) == 0;
}

static const acpi_sdt_header_t *acpi_get_root_table(const acpi_rsdp_t *rsdp, bool *is_xsdt) {
    uint64_t root_phys = 0ULL;

    if (rsdp->revision >= 2U && rsdp->xsdt_address != 0ULL) {
        root_phys = rsdp->xsdt_address;
        *is_xsdt = true;
    } else {
        root_phys = (uint64_t)rsdp->rsdt_address;
        *is_xsdt = false;
    }

    if (root_phys == 0ULL) {
        return NULL;
    }

    const acpi_sdt_header_t *root = acpi_phys_to_virt(root_phys);
    if (!acpi_table_valid(root)) {
        return NULL;
    }

    const char *expected_signature = *is_xsdt ? "XSDT" : "RSDT";
    if (!acpi_signature_equal(root->signature, expected_signature)) {
        return NULL;
    }

    return root;
}

static const acpi_sdt_header_t *acpi_find_table_in_root(const acpi_sdt_header_t *root, bool is_xsdt,
                                                        const char *signature) {
    if (root == NULL || signature == NULL) {
        return NULL;
    }

    const size_t entry_size = is_xsdt ? sizeof(uint64_t) : sizeof(uint32_t);
    if (root->length < ACPI_SDT_HEADER_SIZE) {
        return NULL;
    }

    const size_t entries_count = ((size_t)root->length - ACPI_SDT_HEADER_SIZE) / entry_size;
    const uint8_t *entries = (const uint8_t *)root + ACPI_SDT_HEADER_SIZE;

    for (size_t index = 0U; index < entries_count; ++index) {
        uint64_t table_phys = 0ULL;
        kmemcpy(&table_phys, entries + index * entry_size, entry_size);
        if (table_phys == 0ULL) {
            continue;
        }

        const acpi_sdt_header_t *table = acpi_phys_to_virt(table_phys);
        if (!acpi_table_valid(table)) {
            continue;
        }

        if (acpi_signature_equal(table->signature, signature)) {
            return table;
        }
    }

    return NULL;
}

static bool acpi_parse_fadt(const acpi_sdt_header_t *table, acpi_platform_t *platform) {
    if (table == NULL || table->length < sizeof(acpi_fadt_t)) {
        return false;
    }

    const acpi_fadt_t *fadt = (const acpi_fadt_t *)table;
    platform->acpi_revision = fadt->header.revision;
    platform->sci_interrupt = fadt->sci_interrupt;
    platform->pm_timer_phys = fadt->pm_tmr_blk;
    return true;
}

static bool acpi_parse_madt(const acpi_sdt_header_t *table, acpi_platform_t *platform) {
    if (table == NULL || table->length < sizeof(acpi_madt_t)) {
        return false;
    }

    const acpi_madt_t *madt = (const acpi_madt_t *)table;
    platform->lapic_phys = (uint64_t)madt->lapic_address;
    platform->lapic_flags = madt->flags;

    const uint8_t *cursor = (const uint8_t *)madt + sizeof(acpi_madt_t);
    size_t remaining = (size_t)madt->header.length - sizeof(acpi_madt_t);

    while (remaining >= sizeof(acpi_madt_entry_header_t)) {
        const acpi_madt_entry_header_t *entry = (const acpi_madt_entry_header_t *)cursor;

        if (entry->length < sizeof(acpi_madt_entry_header_t) || entry->length > remaining) {
            return false;
        }

        switch (entry->type) {
            case ACPI_MADT_ENTRY_LAPIC: {
                if (entry->length < sizeof(acpi_madt_lapic_t)) {
                    return false;
                }

                const acpi_madt_lapic_t *lapic = (const acpi_madt_lapic_t *)entry;
                if (platform->lapic_count == 0U) {
                    platform->lapic_id = lapic->lapic_id;
                }
                if (platform->lapic_count == UINT16_MAX) {
                    return false;
                }
                platform->lapic_count++;
                break;
            }
            case ACPI_MADT_ENTRY_IOAPIC: {
                if (entry->length < sizeof(acpi_madt_ioapic_t) ||
                    platform->ioapic_count >= ACPI_MAX_IOAPICS) {
                    return false;
                }

                kmemcpy(&platform->ioapics[platform->ioapic_count], entry,
                        sizeof(platform->ioapics[platform->ioapic_count]));
                platform->ioapic_count++;
                break;
            }
            case ACPI_MADT_ENTRY_ISO: {
                if (entry->length < sizeof(acpi_madt_iso_t) ||
                    platform->iso_count >= ACPI_MAX_ISOS) {
                    return false;
                }

                kmemcpy(&platform->isos[platform->iso_count], entry,
                        sizeof(platform->isos[platform->iso_count]));
                platform->iso_count++;
                break;
            }
            case ACPI_MADT_ENTRY_LAPIC_OVERRIDE: {
                if (entry->length < sizeof(acpi_madt_lapic_override_t)) {
                    return false;
                }

                platform->lapic_phys = ((const acpi_madt_lapic_override_t *)entry)->address;
                break;
            }
            default:
                break;
        }

        cursor += entry->length;
        remaining -= entry->length;
    }

    if (remaining != 0U || platform->lapic_phys == 0ULL) {
        return false;
    }

    return true;
}

acpi_status_t acpi_init(void) {
    if (acpi_status == ACPI_OK) {
        return ACPI_OK;
    }

    if (memmap_get_status() != MEMMAP_OK) {
        return ACPI_ERR_NO_MEMMAP;
    }

#ifndef MONOLITH_HOST_TEST
    if (vmm_get_status() != VMM_OK) {
        return ACPI_ERR_NO_VMM;
    }
#endif

    if (limine_rsdp_request.response == NULL || limine_rsdp_request.response->address == NULL) {
        return ACPI_ERR_NO_RSDP;
    }

    uint64_t rsdp_phys = (uint64_t)(uintptr_t)limine_rsdp_request.response->address;
    if (rsdp_phys == 0ULL) {
        return ACPI_ERR_BAD_RSDP;
    }

    const acpi_rsdp_t *rsdp = acpi_phys_to_virt(rsdp_phys);
    if (rsdp == NULL ||
        kmemcmp(rsdp->signature, ACPI_RSDP_SIGNATURE, sizeof(rsdp->signature)) != 0) {
        return ACPI_ERR_BAD_RSDP;
    }

    if (acpi_checksum(rsdp, ACPI_RSDP_V1_SIZE) != 0U) {
        return ACPI_ERR_BAD_CHECKSUM;
    }

    if (rsdp->revision >= 2U) {
        if (rsdp->length < ACPI_RSDP_V2_SIZE || rsdp->length > ACPI_RSDP_MAX_LENGTH) {
            return ACPI_ERR_BAD_RSDP;
        }

        if (acpi_checksum(rsdp, (size_t)rsdp->length) != 0U) {
            return ACPI_ERR_BAD_CHECKSUM;
        }
    }

    bool is_xsdt = false;
    const acpi_sdt_header_t *root = acpi_get_root_table(rsdp, &is_xsdt);
    if (root == NULL) {
        return ACPI_ERR_NO_ROOT_TABLE;
    }

    const acpi_sdt_header_t *madt_table =
        acpi_find_table_in_root(root, is_xsdt, ACPI_MADT_SIGNATURE);
    if (madt_table == NULL) {
        return ACPI_ERR_NO_MADT;
    }

    const acpi_sdt_header_t *fadt_table =
        acpi_find_table_in_root(root, is_xsdt, ACPI_FADT_SIGNATURE);
    if (fadt_table == NULL) {
        return ACPI_ERR_NO_FADT;
    }

    acpi_platform_t platform;
    kmemset(&platform, 0, sizeof(platform));
    if (!acpi_parse_madt(madt_table, &platform)) {
        return ACPI_ERR_BAD_MADT;
    }
    if (!acpi_parse_fadt(fadt_table, &platform)) {
        return ACPI_ERR_BAD_FADT;
    }

    acpi_rsdp = rsdp;
    acpi_root_table = root;
    acpi_root_is_xsdt = is_xsdt;
    kmemcpy(&acpi_platform, &platform, sizeof(acpi_platform));
    acpi_status = ACPI_OK;
    return ACPI_OK;
}

acpi_status_t acpi_get_status(void) {
    return acpi_status;
}

const acpi_rsdp_t *acpi_get_rsdp(void) {
    return acpi_status == ACPI_OK ? acpi_rsdp : NULL;
}

const acpi_platform_t *acpi_get_platform(void) {
    return acpi_status == ACPI_OK ? &acpi_platform : NULL;
}

const acpi_sdt_header_t *acpi_find_table(const char *signature) {
    if (acpi_status != ACPI_OK || acpi_root_table == NULL || signature == NULL) {
        return NULL;
    }

    return acpi_find_table_in_root(acpi_root_table, acpi_root_is_xsdt, signature);
}

size_t acpi_get_table_count(void) {
    if (acpi_status != ACPI_OK || acpi_root_table == NULL ||
        acpi_root_table->length < ACPI_SDT_HEADER_SIZE) {
        return 0U;
    }

    const size_t entry_size = acpi_root_is_xsdt ? sizeof(uint64_t) : sizeof(uint32_t);
    return ((size_t)acpi_root_table->length - ACPI_SDT_HEADER_SIZE) / entry_size;
}

static void acpi_print_u64_dec(uint64_t value) {
    char buffer[CONV_DEC_STR_MAX];

    if (conv_u64_to_dec(value, buffer, sizeof(buffer)) > 0U) {
        serial_print(buffer);
    }
}

static void acpi_print_u64_hex(uint64_t value) {
    char buffer[CONV_HEX_STR_MAX];

    if (conv_u64_to_hex(value, buffer, sizeof(buffer)) > 0U) {
        serial_print(buffer);
    }
}

void acpi_print_summary(void) {
    if (acpi_status != ACPI_OK) {
        serial_print("[WARN] ACPI: unavailable\n");
        return;
    }

    serial_print("[OK] ACPI: revision=");
    acpi_print_u64_dec((uint64_t)acpi_rsdp->revision);
    serial_print(", root=");
    serial_print(acpi_root_is_xsdt ? "XSDT" : "RSDT");
    serial_print(", entries=");
    acpi_print_u64_dec((uint64_t)acpi_get_table_count());
    serial_print(", LAPIC=");
    acpi_print_u64_hex(acpi_platform.lapic_phys);
    if (acpi_platform.ioapic_count > 0U) {
        serial_print(", IOAPIC=");
        acpi_print_u64_hex((uint64_t)acpi_platform.ioapics[0].address);
        serial_print(", GSI=");
        acpi_print_u64_dec((uint64_t)acpi_platform.ioapics[0].gsi_base);
    } else {
        serial_print(", IOAPIC=none");
    }
    serial_print(", ISO=");
    acpi_print_u64_dec((uint64_t)acpi_platform.iso_count);
    serial_print("\n");
}

#ifdef MONOLITH_HOST_TEST
void acpi_test_reset(void) {
    acpi_status = ACPI_NOT_INITIALIZED;
    acpi_rsdp = NULL;
    acpi_root_table = NULL;
    acpi_root_is_xsdt = false;
    kmemset(&acpi_platform, 0, sizeof(acpi_platform));
}
#endif
