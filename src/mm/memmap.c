/**
 * @file memmap.c
 * @brief Реализация разбора, нормализации и хранения карты физической памяти от Limine.
 *
 * @details
 * Зачем нужен этот файл:
 *   Считывает сырые ответы загрузчика (`limine_memmap_request` и `limine_hhdm_request`),
 *   переводит типы регионов Limine во внутренний enum `memmap_entry_type_t`, подсчитывает
 *   суммарный объём доступной (`usable`) и возвращаемой (`reclaimable`) памяти, находит
 *   верхнюю границу физических адресов и сохраняет до `MEMMAP_MAX_ENTRIES` (256) записей
 *   в собственный статический массив `memmap_entries[]`.
 *
 * Как это работает:
 *   - При вычислении границ (`base + length`) и сумм используется `add_u64_overflow()`,
 *     чтобы защититься от целочисленного переполнения 64-битных адресов.
 *   - Предоставляет функции перебора (`memmap_for_each_type`) и вывода сводки в `COM1`
 *     (`memmap_print_summary`), чтобы при загрузке ядра сразу видеть раскладку ОЗУ.
 *
 * Словарь терминов для разработчика:
 *   - **Переполнение `uint64_t`**: ситуация, когда сумма двух 64-битных чисел превышает
 *     `UINT64_MAX` и «заворачивается» в ноль; без проверки это может привести к обходу
 *     проверок границ памяти.
 *   - **HHDM / USABLE / Reclaimable**: см. подробное описание в `include/mm/memmap.h`.
 */

#include "mm/memmap.h"

#include <limine.h>

#include "idt/idt.h"
#include "lib/conv.h"
#include "limine_reqs.h"

static memmap_entry_t memmap_entries[MEMMAP_MAX_ENTRIES];
static size_t memmap_entry_count = 0U;
static uint64_t memmap_total_usable = 0U;
static uint64_t memmap_total_reclaimable = 0U;
static uint64_t memmap_highest_address = 0U;
static uint64_t memmap_hhdm_offset = 0U;
static memmap_status_t memmap_status = MEMMAP_NOT_INITIALIZED;

static memmap_entry_type_t map_limine_type(uint64_t limine_type) {
    switch (limine_type) {
        case LIMINE_MEMMAP_USABLE:
            return MEMMAP_ENTRY_USABLE;
        case LIMINE_MEMMAP_RESERVED:
            return MEMMAP_ENTRY_RESERVED;
        case LIMINE_MEMMAP_ACPI_RECLAIMABLE:
            return MEMMAP_ENTRY_ACPI_RECLAIMABLE;
        case LIMINE_MEMMAP_ACPI_NVS:
            return MEMMAP_ENTRY_ACPI_NVS;
        case LIMINE_MEMMAP_BAD_MEMORY:
            return MEMMAP_ENTRY_BAD_MEMORY;
        case LIMINE_MEMMAP_BOOTLOADER_RECLAIMABLE:
            return MEMMAP_ENTRY_BOOTLOADER_RECLAIMABLE;
        case LIMINE_MEMMAP_KERNEL_AND_MODULES:
            return MEMMAP_ENTRY_KERNEL_AND_MODULES;
        case LIMINE_MEMMAP_FRAMEBUFFER:
            return MEMMAP_ENTRY_FRAMEBUFFER;
        default:
            return MEMMAP_ENTRY_UNKNOWN;
    }
}

static bool is_power_of_two(uint64_t value) {
    return value != 0U && (value & (value - 1U)) == 0U;
}

static bool add_u64_overflow(uint64_t a, uint64_t b, uint64_t *out) {
    if (b > UINT64_MAX - a) {
        return true;
    }
    *out = a + b;
    return false;
}

static void reset_memmap_state(void) {
    memmap_entry_count = 0U;
    memmap_total_usable = 0U;
    memmap_total_reclaimable = 0U;
    memmap_highest_address = 0U;
    memmap_hhdm_offset = 0U;
    memmap_status = MEMMAP_NOT_INITIALIZED;
}

memmap_status_t memmap_init(void) {
    if (memmap_status != MEMMAP_NOT_INITIALIZED) {
        return memmap_status;
    }

    const volatile struct limine_memmap_response *resp = limine_memmap_request.response;
    if (resp == NULL) {
        memmap_status = MEMMAP_ERR_NO_RESPONSE;
        return memmap_status;
    }
    if (resp->entry_count == 0U) {
        memmap_status = MEMMAP_ERR_EMPTY;
        return memmap_status;
    }
    if (resp->entries == NULL) {
        memmap_status = MEMMAP_ERR_INVALID_ENTRIES;
        return memmap_status;
    }

    const volatile struct limine_hhdm_response *hhdm_resp = limine_hhdm_request.response;
    if (hhdm_resp == NULL) {
        memmap_status = MEMMAP_ERR_NO_HHDM;
        return memmap_status;
    }

    reset_memmap_state();

    for (uint64_t i = 0U; i < resp->entry_count; i++) {
        const struct limine_memmap_entry *src = resp->entries[i];
        if (src == NULL) {
            continue;
        }

        memmap_entry_type_t type = map_limine_type(src->type);
        if (type == MEMMAP_ENTRY_USABLE) {
            uint64_t next_usable = 0U;
            memmap_total_usable = add_u64_overflow(memmap_total_usable, src->length, &next_usable)
                                      ? UINT64_MAX
                                      : next_usable;
        } else if (type == MEMMAP_ENTRY_BOOTLOADER_RECLAIMABLE ||
                   type == MEMMAP_ENTRY_ACPI_RECLAIMABLE) {
            uint64_t next_recl = 0U;
            memmap_total_reclaimable =
                add_u64_overflow(memmap_total_reclaimable, src->length, &next_recl) ? UINT64_MAX
                                                                                    : next_recl;
        }

        uint64_t end = 0U;
        if (add_u64_overflow(src->base, src->length, &end)) {
            end = UINT64_MAX;
        }
        if (end > memmap_highest_address) {
            memmap_highest_address = end;
        }

        /* Копируем записи в статический буфер ядра, чтобы не зависеть от памяти Limine. */
        if (memmap_entry_count < MEMMAP_MAX_ENTRIES) {
            memmap_entries[memmap_entry_count].base = src->base;
            memmap_entries[memmap_entry_count].length = src->length;
            memmap_entries[memmap_entry_count].type = type;
            memmap_entry_count++;
        }
    }

    if (memmap_entry_count == 0U) {
        reset_memmap_state();
        memmap_status = MEMMAP_ERR_INVALID_ENTRIES;
        return memmap_status;
    }

    memmap_hhdm_offset = hhdm_resp->offset;
    memmap_status = MEMMAP_OK;
    return memmap_status;
}

memmap_status_t memmap_get_status(void) {
    return memmap_status;
}

size_t memmap_get_entry_count(void) {
    return memmap_entry_count;
}

const memmap_entry_t *memmap_get_entry(size_t index) {
    if (memmap_status != MEMMAP_OK || index >= memmap_entry_count) {
        return NULL;
    }
    return &memmap_entries[index];
}

uint64_t memmap_get_total_usable(void) {
    return memmap_total_usable;
}

uint64_t memmap_get_total_reclaimable(void) {
    return memmap_total_reclaimable;
}

uint64_t memmap_get_highest_address(void) {
    return memmap_highest_address;
}

uint64_t memmap_get_hhdm_offset(void) {
    return memmap_hhdm_offset;
}

size_t memmap_for_each_type(memmap_entry_type_t type, memmap_iter_cb_t cb, void *ctx) {
    if (memmap_status != MEMMAP_OK || cb == NULL) {
        return 0U;
    }

    size_t matched = 0U;
    for (size_t i = 0U; i < memmap_entry_count; i++) {
        if (memmap_entries[i].type != type) {
            continue;
        }
        matched++;
        if (!cb(&memmap_entries[i], ctx)) {
            break;
        }
    }
    return matched;
}

bool memmap_find_free_region(uint64_t size, uint64_t align, uint64_t *out_base) {
    if (memmap_status != MEMMAP_OK || out_base == NULL || size == 0U || !is_power_of_two(align)) {
        return false;
    }

    for (size_t i = 0U; i < memmap_entry_count; i++) {
        const memmap_entry_t *entry = &memmap_entries[i];
        if (entry->type != MEMMAP_ENTRY_USABLE) {
            continue;
        }

        uint64_t end = 0U;
        if (add_u64_overflow(entry->base, entry->length, &end)) {
            continue;
        }

        uint64_t unaligned_start = 0U;
        if (add_u64_overflow(entry->base, align - 1U, &unaligned_start)) {
            continue;
        }

        uint64_t aligned_start = unaligned_start & ~(align - 1U);
        if (end < aligned_start || (end - aligned_start) < size) {
            continue;
        }

        *out_base = aligned_start;
        return true;
    }

    return false;
}

static void print_u64_dec(uint64_t value) {
    char buf[CONV_DEC_STR_MAX];
    if (conv_u64_to_dec(value, buf, sizeof(buf)) > 0U) {
        serial_print(buf);
    }
}

static void print_u64_hex(uint64_t value) {
    char buf[CONV_HEX_STR_MAX];
    if (conv_u64_to_hex(value, buf, sizeof(buf)) > 0U) {
        serial_print(buf);
    }
}

void memmap_print_summary(void) {
    if (memmap_status != MEMMAP_OK) {
        serial_print("[WARN] MEMMAP: unavailable (status=");
        print_u64_dec((uint64_t)memmap_status);
        serial_print(")\n");
        return;
    }

    serial_print("[OK] MEMMAP: entries=");
    print_u64_dec((uint64_t)memmap_entry_count);
    serial_print(", usable=");
    print_u64_hex(memmap_total_usable);
    serial_print(", highest=");
    print_u64_hex(memmap_highest_address);
    serial_print(", hhdm=");
    print_u64_hex(memmap_hhdm_offset);
    serial_print("\n");
}
