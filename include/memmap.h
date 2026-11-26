#ifndef MONOLITH_MM_MEMMAP_H
#define MONOLITH_MM_MEMMAP_H

#include <stdint.h>
#include <stddef.h>

typedef enum {
    MEMMAP_NOT_INITIALIZED = 0,   // ещё не вызывали memmap_init
    MEMMAP_OK,
    MEMMAP_ERR_NO_RESPONSE,
    MEMMAP_ERR_EMPTY,
    MEMMAP_ERR_NO_MEMORY,         // не удалось выделить память под копию
} memmap_status_t;

// Тип записи — дублируем limine, чтобы не тащить limine.h в каждый файл
typedef enum {
    MEMMAP_ENTRY_USABLE      = 0,
    MEMMAP_ENTRY_RESERVED    = 1,
    MEMMAP_ENTRY_ACPI_RECL   = 2,
    MEMMAP_ENTRY_ACPI_NVS    = 3,
    MEMMAP_ENTRY_BAD_MEMORY  = 4,
    MEMMAP_ENTRY_BOOTLOADER_RECL = 5,
    MEMMAP_ENTRY_KERNEL_AND_MODULES = 6,
    MEMMAP_ENTRY_FRAMEBUFFER = 7,
    MEMMAP_ENTRY_UNKNOWN     = 0xFF
} memmap_entry_type_t;

typedef struct {
    uint64_t base;
    uint64_t length;
    memmap_entry_type_t type;
} memmap_entry_t;

// Инициализация: разбирает ответ Limine и сохраняет копию карты.
memmap_status_t memmap_init(void);

// Статус инициализации (можно вызывать до init).
memmap_status_t memmap_get_status(void);
int             memmap_is_initialized(void);

// Статистика (0, если не инициализировано).
uint64_t memmap_get_total_usable(void);
uint64_t memmap_get_total_reclaimable(void);
uint64_t memmap_get_highest_address(void);

// Доступ к сохранённой карте.
size_t              memmap_get_entry_count(void);
const memmap_entry_t *memmap_get_entry(size_t index);
const memmap_entry_t *memmap_get_entries(void);   // указатель на весь массив

// Поиск свободного региона выравниванием align (степень двойки),
// возвращает 1 и заполняет *out_base, если найден.
int memmap_find_free_region(uint64_t size, uint64_t align, uint64_t *out_base);

#endif // MONOLITH_MM_MEMMAP_H