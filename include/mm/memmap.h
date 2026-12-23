/**
 * @file memmap.h
 * @brief Интерфейс карты физической памяти (Memory Map) и доступа к смещению HHDM.
 *
 * @details
 * Зачем нужен этот файл:
 *   Когда ядро запускается, оно не знает, сколько оперативной памяти установлено в компьютере
 *   и где она находится. Физическое адресное пространство не является сплошным куском RAM:
 *   в нём есть «дыры» под память видеокарты (Framebuffer), регистры устройств (MMIO),
 *   таблицы прошивки (ACPI), область самого ядра и данные загрузчика. Загрузчик Limine
 *   получает эту карту от BIOS/UEFI и передаёт ядру. Модуль `memmap` копирует карту в
 *   статическую память ядра и предоставляет удобный API другим подсистемам (PMM, VMM, ACPI).
 *
 *   Зачем копировать карту к себе:
 *   Структуры ответа Limine лежат в области `BOOTLOADER_RECLAIMABLE`. Когда ядро начнёт
 *   переиспользовать память загрузчика, оригинальная таблица Limine может быть перезаписана.
 *
 * Словарь терминов для разработчика:
 *   - **Карта памяти (Memory Map)**: список диапазонов физических адресов `[base, base+length)`
 *     с типом каждого региона (`USABLE`, `RESERVED`, `ACPI_RECLAIMABLE` и др.).
 *   - **USABLE**: свободная оперативная память, которую ядро может безопасно отдавать
 *     физическому менеджеру памяти (PMM).
 *   - **Reclaimable (ACPI / Bootloader)**: память, временно занятая загрузчиком или
 *     таблицами ACPI, которую можно освободить после того, как ядро скопирует нужные данные.
 *   - **ACPI NVS (Non-Volatile Storage)**: область памяти прошивки, которую ОС не имеет
 *     права перезаписывать.
 *   - **HHDM (Higher Half Direct Map)**: виртуальный базовый адрес, по которому Limine
 *     линейно отобразил всю физическую память (`virt = phys + hhdm_offset`). Это позволяет
 *     ядру обращаться к любому физическому адресу через обычный указатель C.
 */

#ifndef MONOLITH_MM_MEMMAP_H
#define MONOLITH_MM_MEMMAP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief Максимальное количество записей карты памяти, сохраняемых ядром. */
#define MEMMAP_MAX_ENTRIES 256U

/**
 * @brief Статус инициализации подсистемы карты памяти.
 */
typedef enum {
    MEMMAP_OK = 0,              /**< Карта памяти успешно разобрана и сохранена. */
    MEMMAP_NOT_INITIALIZED,     /**< Инициализация ещё не выполнялась. */
    MEMMAP_ERR_NO_RESPONSE,     /**< Загрузчик не вернул ответ на memmap-запрос. */
    MEMMAP_ERR_EMPTY,           /**< Карта памяти не содержит ни одной записи. */
    MEMMAP_ERR_INVALID_ENTRIES, /**< Массив записей отсутствует или повреждён. */
    MEMMAP_ERR_NO_HHDM          /**< Загрузчик не вернул ответ на HHDM-запрос. */
} memmap_status_t;

/**
 * @brief Нормализованные типы регионов физической памяти.
 */
typedef enum {
    MEMMAP_ENTRY_USABLE = 0,
    MEMMAP_ENTRY_RESERVED,
    MEMMAP_ENTRY_ACPI_RECLAIMABLE,
    MEMMAP_ENTRY_ACPI_NVS,
    MEMMAP_ENTRY_BAD_MEMORY,
    MEMMAP_ENTRY_BOOTLOADER_RECLAIMABLE,
    MEMMAP_ENTRY_KERNEL_AND_MODULES,
    MEMMAP_ENTRY_FRAMEBUFFER,
    MEMMAP_ENTRY_UNKNOWN
} memmap_entry_type_t;

/**
 * @brief Собственная запись карты памяти ядра, независимая от памяти загрузчика.
 */
typedef struct {
    uint64_t base;            /**< Физический базовый адрес региона. */
    uint64_t length;          /**< Размер региона в байтах. */
    memmap_entry_type_t type; /**< Тип региона памяти. */
} memmap_entry_t;

/**
 * @brief Callback-функция для перебора записей карты памяти заданного типа.
 *
 * @param entry Указатель на текущую запись (не NULL).
 * @param ctx Пользовательский контекст, переданный в memmap_for_each_type().
 * @return true для продолжения перебора, false для досрочной остановки.
 */
typedef bool (*memmap_iter_cb_t)(const memmap_entry_t *entry, void *ctx);

/**
 * @brief Разбирает карту памяти Limine и сохраняет её в статическое хранилище ядра.
 *
 * Безопасна при повторном вызове: возвращает уже зафиксированный статус.
 * При отсутствии ответа загрузчика не вызывает панику, а возвращает код ошибки.
 *
 * @return Статус инициализации из enum memmap_status_t.
 */
memmap_status_t memmap_init(void);

/**
 * @brief Возвращает текущий статус подсистемы карты памяти.
 *
 * @return Текущий memmap_status_t.
 */
memmap_status_t memmap_get_status(void);

/**
 * @brief Возвращает количество сохранённых записей карты памяти.
 *
 * @return Число записей (не более MEMMAP_MAX_ENTRIES), 0 до инициализации.
 */
size_t memmap_get_entry_count(void);

/**
 * @brief Возвращает сохранённую запись карты памяти по индексу.
 *
 * @param index Индекс записи в диапазоне [0, memmap_get_entry_count()).
 * @return Указатель на запись или NULL, если индекс вне диапазона.
 */
const memmap_entry_t *memmap_get_entry(size_t index);

/**
 * @brief Возвращает суммарный объём доступной (usable) физической памяти.
 *
 * @return Объём в байтах.
 */
uint64_t memmap_get_total_usable(void);

/**
 * @brief Возвращает суммарный объём reclaimable-памяти (bootloader + ACPI reclaimable).
 *
 * @return Объём в байтах.
 */
uint64_t memmap_get_total_reclaimable(void);

/**
 * @brief Возвращает максимальный физический адрес среди всех регионов карты памяти.
 *
 * @return Верхняя граница физического адресного пространства в байтах.
 */
uint64_t memmap_get_highest_address(void);

/**
 * @brief Возвращает смещение Higher Half Direct Map (HHDM), полученное от Limine.
 *
 * @return Виртуальный базовый адрес прямого отображения физической памяти, 0 при ошибке.
 */
uint64_t memmap_get_hhdm_offset(void);

/**
 * @brief Перебирает сохранённые записи карты памяти заданного типа.
 *
 * @param type Искомый тип региона памяти.
 * @param cb Callback-функция (при NULL перебор не выполняется).
 * @param ctx Произвольный указатель контекста, передаваемый в cb.
 * @return Количество записей указанного типа, переданных в cb.
 */
size_t memmap_for_each_type(memmap_entry_type_t type, memmap_iter_cb_t cb, void *ctx);

/**
 * @brief Ищет первый доступный (usable) регион памяти заданного размера и выравнивания.
 *
 * @param size Требуемый размер в байтах (должен быть > 0).
 * @param align Требуемое выравнивание в байтах (должно быть степенью двойки, != 0).
 * @param out_base Выходной указатель для физического базового адреса (не NULL).
 * @return true, если подходящий регион найден, иначе false.
 */
bool memmap_find_free_region(uint64_t size, uint64_t align, uint64_t *out_base);

/**
 * @brief Печатает сводку по карте памяти в последовательный порт.
 */
void memmap_print_summary(void);

#endif /* MONOLITH_MM_MEMMAP_H */
