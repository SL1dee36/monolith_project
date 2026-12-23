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

    if (limine_rsdp_request.response == NULL ||
        limine_rsdp_request.response->address == NULL) {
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

    acpi_rsdp = rsdp;
    acpi_root_table = root;
    acpi_root_is_xsdt = is_xsdt;
    acpi_status = ACPI_OK;
    return ACPI_OK;
}

acpi_status_t acpi_get_status(void) {
    return acpi_status;
}

const acpi_rsdp_t *acpi_get_rsdp(void) {
    return acpi_status == ACPI_OK ? acpi_rsdp : NULL;
}

const acpi_sdt_header_t *acpi_find_table(const char *signature) {
    if (acpi_status != ACPI_OK || acpi_root_table == NULL || signature == NULL) {
        return NULL;
    }

    const size_t entry_size = acpi_root_is_xsdt ? sizeof(uint64_t) : sizeof(uint32_t);
    if (acpi_root_table->length < ACPI_SDT_HEADER_SIZE) {
        return NULL;
    }

    const size_t entries_count =
        ((size_t)acpi_root_table->length - ACPI_SDT_HEADER_SIZE) / entry_size;
    const uint8_t *entries = (const uint8_t *)acpi_root_table + ACPI_SDT_HEADER_SIZE;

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
    serial_print("\n");
}

#ifdef MONOLITH_HOST_TEST
void acpi_test_reset(void) {
    acpi_status = ACPI_NOT_INITIALIZED;
    acpi_rsdp = NULL;
    acpi_root_table = NULL;
    acpi_root_is_xsdt = false;
}
#endif
