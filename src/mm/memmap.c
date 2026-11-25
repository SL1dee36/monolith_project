#include "memmap.h"
#include "limine_reqs.h"
#include <limine.h>

// --- Статическое состояние ---------------------------------------------------
static memmap_entry_t   *entries         = NULL;   // копия карты
static size_t            entry_count     = 0;
static uint64_t          total_usable    = 0;
static uint64_t          total_reclaimable = 0;
static uint64_t          highest_address = 0;
static memmap_status_t   status          = MEMMAP_NOT_INITIALIZED;

// --- Вспомогательное: маппинг типа Limine -> наш тип -------------------------
static memmap_entry_type_t map_type(uint64_t limine_type) {
    switch (limine_type) {
        case LIMINE_MEMMAP_USABLE:                 return MEMMAP_ENTRY_USABLE;
        case LIMINE_MEMMAP_RESERVED:               return MEMMAP_ENTRY_RESERVED;
        case LIMINE_MEMMAP_ACPI_RECLAIMABLE:       return MEMMAP_ENTRY_ACPI_RECL;
        case LIMINE_MEMMAP_ACPI_NVS:               return MEMMAP_ENTRY_ACPI_NVS;
        case LIMINE_MEMMAP_BAD_MEMORY:             return MEMMAP_ENTRY_BAD_MEMORY;
        case LIMINE_MEMMAP_BOOTLOADER_RECLAIMABLE: return MEMMAP_ENTRY_BOOTLOADER_RECL;
        case LIMINE_MEMMAP_KERNEL_AND_MODULES:     return MEMMAP_ENTRY_KERNEL_AND_MODULES;
        case LIMINE_MEMMAP_FRAMEBUFFER:            return MEMMAP_ENTRY_FRAMEBUFFER;
        default:                                   return MEMMAP_ENTRY_UNKNOWN;
    }
}

// --- Инициализация -----------------------------------------------------------
memmap_status_t memmap_init(void) {
    // Уже инициализировались (успешно или нет) — возвращаем сохранённый статус.
    if (status != MEMMAP_NOT_INITIALIZED) {
        return status;
    }

    struct limine_memmap_response *resp = memmap_request.response;
    if (!resp) {
        status = MEMMAP_ERR_NO_RESPONSE;
        return status;
    }
    if (resp->entry_count == 0) {
        status = MEMMAP_ERR_EMPTY;
        return status;
    }

    // --- Выделяем память под копию -------------------------------------------
    // В учебном проекте здесь может быть kmalloc. Пока — статический буфер,
    // чтобы не зависеть от аллокатора (он сам ещё не готов).
    #define MEMMAP_MAX_ENTRIES 256
    static memmap_entry_t static_entries[MEMMAP_MAX_ENTRIES];

    size_t n = resp->entry_count;
    if (n > MEMMAP_MAX_ENTRIES) {
        n = MEMMAP_MAX_ENTRIES;   // обрезаем, но статистику считаем по всем
    }

    total_usable      = 0;
    total_reclaimable = 0;
    highest_address   = 0;
    entry_count       = 0;

    for (uint64_t i = 0; i < resp->entry_count; i++) {
        struct limine_memmap_entry *src = resp->entries[i];
        if (!src) continue;

        if (src->type == LIMINE_MEMMAP_USABLE) {
            total_usable += src->length;
        } else if (src->type == LIMINE_MEMMAP_BOOTLOADER_RECLAIMABLE) {
            total_reclaimable += src->length;
        }

        // Wrap-around guard: если length > UINT64_MAX - base — регион битый,
        // не даём end переполниться.
        uint64_t end;
        if (src->length > UINT64_MAX - src->base) {
            end = UINT64_MAX;
        } else {
            end = src->base + src->length;
        }
        if (end > highest_address) highest_address = end;

        if (entry_count < n) {
            static_entries[entry_count].base   = src->base;
            static_entries[entry_count].length = src->length;
            static_entries[entry_count].type   = map_type(src->type);
            entry_count++;
        }
    }

    entries = static_entries;
    status  = MEMMAP_OK;
    return status;
}

// --- Статус ------------------------------------------------------------------
memmap_status_t memmap_get_status(void)     { return status; }
int             memmap_is_initialized(void) { return status == MEMMAP_OK; }

// --- Статистика (без ленивой инициализации) ---------------------------------
uint64_t memmap_get_total_usable(void)      { return total_usable; }
uint64_t memmap_get_total_reclaimable(void) { return total_reclaimable; }
uint64_t memmap_get_highest_address(void)   { return highest_address; }

// --- Доступ к карте ----------------------------------------------------------
size_t memmap_get_entry_count(void) { return entry_count; }

const memmap_entry_t *memmap_get_entry(size_t index) {
    if (index >= entry_count) return NULL;
    return &entries[index];
}

const memmap_entry_t *memmap_get_entries(void) { return entries; }

// --- Поиск свободного региона -----------------------------------------------
int memmap_find_free_region(uint64_t size, uint64_t align, uint64_t *out_base) {
    if (!out_base || size == 0) return 0;

    // align должен быть степенью двойки; 0 -> трактуем как 1
    if (align == 0) align = 1;
    if (align & (align - 1)) return 0;   // не степень двойки

    for (size_t i = 0; i < entry_count; i++) {
        const memmap_entry_t *e = &entries[i];
        if (e->type != MEMMAP_ENTRY_USABLE) continue;

        // Wrap-around guard: битый регион — пропускаем
        if (e->length > UINT64_MAX - e->base) continue;
        uint64_t end = e->base + e->length;

        uint64_t start = (e->base + align - 1) & ~(align - 1);
        if (start < e->base) continue;   // переполнение при выравнивании
        if (end < start)     continue;   // регион слишком мал
        if (end - start >= size) {
            *out_base = start;
            return 1;
        }
    }
    return 0;
}