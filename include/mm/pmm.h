#ifndef MONOLITH_MM_PMM_H
#define MONOLITH_MM_PMM_H

#include <stdbool.h>
#include <stdint.h>

/** @brief Размер одного физического фрейма (страницы) в байтах (4 KiB). */
#define PMM_PAGE_SIZE 4096ULL

/**
 * @brief Статус инициализации физического менеджера памяти (PMM).
 */
typedef enum {
    PMM_OK = 0,               /**< PMM успешно инициализирован и готов к работе. */
    PMM_NOT_INITIALIZED,      /**< Инициализация PMM ещё не выполнялась. */
    PMM_ERR_MEMMAP_NOT_READY, /**< Карта памяти (memmap) не инициализирована. */
    PMM_ERR_NO_MEMORY,        /**< Нет доступной физической памяти или некорректный HHDM. */
    PMM_ERR_NO_BITMAP_SPACE,  /**< Не найден непрерывный USABLE-регион под bitmap. */
    PMM_ERR_HHDM_OVERFLOW     /**< Переполнение при отображении bitmap через HHDM. */
} pmm_status_t;

/**
 * @brief Инициализирует физический менеджер памяти (bitmap allocator) поверх memmap и HHDM.
 *
 * Безопасна при повторном вызове: возвращает уже зафиксированный статус.
 *
 * @return Статус инициализации из enum pmm_status_t.
 */
pmm_status_t pmm_init(void);

/**
 * @brief Возвращает текущий статус подсистемы PMM.
 *
 * @return Текущий pmm_status_t.
 */
pmm_status_t pmm_get_status(void);

/**
 * @brief Выделяет один свободный физический фрейм размером PMM_PAGE_SIZE (4 KiB).
 *
 * @return Физический адрес фрейма (выровненный на 4 KiB) или 0 при OOM / ошибке.
 */
uint64_t pmm_alloc_frame(void);

/**
 * @brief Освобождает ранее выделенный физический фрейм размером PMM_PAGE_SIZE.
 *
 * Проверяет инициализацию PMM, выравнивание на 4 KiB, границы памяти,
 * принадлежность фрейма к USABLE-памяти (защита ядра, загрузчика, MMIO, ACPI и т.д.),
 * защиту нулевой страницы и области bitmap, а также защиту от двойного free.
 *
 * @param phys_addr Физический адрес освобождаемого фрейма.
 * @return true, если фрейм успешно освобождён, иначе false.
 */
bool pmm_free_frame(uint64_t phys_addr);

/**
 * @brief Возвращает общее количество отслеживаемых физических фреймов.
 *
 * @return Общее число фреймов, 0 до инициализации.
 */
uint64_t pmm_get_total_frames(void);

/**
 * @brief Возвращает текущее количество свободных физических фреймов.
 *
 * @return Число свободных фреймов.
 */
uint64_t pmm_get_free_frames(void);

/**
 * @brief Возвращает текущее количество занятых (или зарезервированных) фреймов.
 *
 * @return Число занятых фреймов.
 */
uint64_t pmm_get_used_frames(void);

/**
 * @brief Печатает сводку состояния PMM в последовательный порт.
 */
void pmm_print_summary(void);

#endif /* MONOLITH_MM_PMM_H */
