#ifndef MONOLITH_MM_VMM_H
#define MONOLITH_MM_VMM_H

#include <stdbool.h>
#include <stdint.h>

/** @brief Размер одной виртуальной страницы в байтах (4 KiB). */
#define VMM_PAGE_SIZE 4096ULL

/** @name Флаги записей таблиц страниц x86_64 (PTE / PDE / PDPTE / PML4E)
 * @{
 */
/** @brief Страница присутствует в физической памяти. */
#define VMM_PAGE_PRESENT (1ULL << 0)
/** @brief Разрешена запись в страницу. */
#define VMM_PAGE_WRITE (1ULL << 1)
/** @brief Разрешён доступ из Ring 3 (user-space). */
#define VMM_PAGE_USER (1ULL << 2)
/** @brief Режим сквозной записи (PWT). */
#define VMM_PAGE_WRITE_THROUGH (1ULL << 3)
/** @brief Запрет кэширования страницы (PCD, для MMIO). */
#define VMM_PAGE_CACHE_DISABLE (1ULL << 4)
/** @brief Устанавливается CPU при обращении. */
#define VMM_PAGE_ACCESSED (1ULL << 5)
/** @brief Устанавливается CPU при записи. */
#define VMM_PAGE_DIRTY (1ULL << 6)
/** @brief Большая страница (PS: 2 MiB в PD или 1 GiB в PDPT). */
#define VMM_PAGE_HUGE (1ULL << 7)
/** @brief Глобальная страница (не сбрасывается через CR3). */
#define VMM_PAGE_GLOBAL (1ULL << 8)
/** @brief Запрет исполнения кода (No-Execute, требует EFER.NXE). */
#define VMM_PAGE_NX (1ULL << 63)
/** @} */

/**
 * @brief Статус инициализации менеджера виртуальной памяти (VMM).
 */
typedef enum {
    /** VMM успешно инициализирован и готов к работе. */
    VMM_OK = 0,
    /** Инициализация VMM ещё не выполнялась. */
    VMM_NOT_INITIALIZED,
    /** Физический менеджер памяти (PMM) не инициализирован. */
    VMM_ERR_PMM_NOT_READY,
    /** Недоступно смещение HHDM из карты памяти. */
    VMM_ERR_NO_HHDM,
    /** Регистр CR3 содержит некорректный физический адрес PML4. */
    VMM_ERR_INVALID_CR3
} vmm_status_t;

/**
 * @brief Дескриптор виртуального адресного пространства (корневая таблица PML4).
 */
typedef struct {
    uint64_t pml4_phys; /**< Физический адрес таблицы PML4, выровненный на 4 KiB. */
} vmm_space_t;

/**
 * @brief Инициализирует менеджер виртуальной памяти (VMM) поверх PMM и HHDM.
 *
 * Фиксирует текущую таблицу страниц ядра из CR3. Безопасна при повторном вызове.
 *
 * @return Статус инициализации из enum vmm_status_t.
 */
vmm_status_t vmm_init(void);

/**
 * @brief Возвращает текущий статус подсистемы VMM.
 *
 * @return Текущий vmm_status_t.
 */
vmm_status_t vmm_get_status(void);

/**
 * @brief Возвращает дескриптор адресного пространства ядра.
 *
 * @return Указатель на vmm_space_t ядра или NULL, если VMM не инициализирован.
 */
vmm_space_t *vmm_get_kernel_space(void);

/**
 * @brief Отображает 4 KiB виртуальную страницу на физический фрейм.
 *
 * При необходимости лениво выделяет промежуточные таблицы (PDPT, PD, PT) через PMM.
 * При нехватке памяти (OOM) откатывает все созданные в этом вызове таблицы без утечек.
 * Если space является активным адресным пространством, сбрасывает TLB для virt_addr.
 *
 * @param space Целевое адресное пространство (NULL означает пространство ядра).
 * @param virt_addr Виртуальный адрес (канонический, выровненный на 4 KiB).
 * @param phys_addr Физический адрес фрейма (выровненный на 4 KiB).
 * @param flags Комбинация флагов VMM_PAGE_* (флаг VMM_PAGE_PRESENT добавляется автоматически).
 * @return true при успешном отображении, иначе false.
 */
bool vmm_map_page(vmm_space_t *space, uint64_t virt_addr, uint64_t phys_addr, uint64_t flags);

/**
 * @brief Снимает отображение 4 KiB виртуальной страницы.
 *
 * Если space является активным адресным пространством, инвалидирует запись в TLB.
 *
 * @param space Целевое адресное пространство (NULL означает пространство ядра).
 * @param virt_addr Виртуальный адрес (канонический, выровненный на 4 KiB).
 * @return true, если отображение было найдено и снято, иначе false.
 */
bool vmm_unmap_page(vmm_space_t *space, uint64_t virt_addr);

/**
 * @brief Транслирует виртуальный адрес в физический и возвращает флаги страницы.
 *
 * Поддерживает 4 KiB страницы, а также 2 MiB и 1 GiB страницы (например, HHDM Limine).
 *
 * @param space Адресное пространство (NULL означает пространство ядра).
 * @param virt_addr Проверяемый виртуальный адрес (канонический).
 * @param out_phys Выходной физический адрес (может быть NULL).
 * @param out_flags Выходные флаги PTE (может быть NULL).
 * @return true, если страница отображена, иначе false.
 */
bool vmm_virt_to_phys(const vmm_space_t *space, uint64_t virt_addr, uint64_t *out_phys,
                      uint64_t *out_flags);

/**
 * @brief Создаёт новое виртуальное адресное пространство.
 *
 * Выделяет корневую таблицу PML4 и копирует общую верхнюю половину ядра (индексы 256..511).
 *
 * @param out_space Выходной дескриптор нового адресного пространства.
 * @return true при успехе, иначе false.
 */
bool vmm_create_space(vmm_space_t *out_space);

/**
 * @brief Освобождает таблицы страниц нижней половины (индексы 0..255) и саму PML4.
 *
 * Не освобождает текущее активное пространство (в CR3), пространство ядра
 * и физические фреймы данных, на которые указывают листовые PTE.
 *
 * @param space Дескриптор уничтожаемого адресного пространства.
 */
void vmm_destroy_space(vmm_space_t *space);

/**
 * @brief Клонирует виртуальное адресное пространство вместе с 4 KiB страницами нижней половины.
 *
 * Верхняя половина ядра (индексы 256..511) разделяется, а для всех отображённых
 * 4 KiB страниц нижней половины (0..255) выделяются и копируются новые физические фреймы.
 * При нехватке памяти (OOM) полностью откатывает все выделенные фреймы и таблицы.
 *
 * @param src Исходное адресное пространство (NULL означает пространство ядра).
 * @param out_dst Выходной дескриптор нового адресного пространства.
 * @return true при успехе, иначе false.
 */
bool vmm_clone_space(const vmm_space_t *src, vmm_space_t *out_dst);

/**
 * @brief Переключает активное адресное пространство в регистре CR3.
 *
 * @param space Целевое адресное пространство (NULL означает пространство ядра).
 * @return true при успешном переключении, иначе false.
 */
bool vmm_switch_space(const vmm_space_t *space);

/**
 * @brief Инвалидирует запись TLB для указанного виртуального адреса (инструкция invlpg).
 *
 * @param virt_addr Виртуальный адрес страницы.
 */
void vmm_invlpg(uint64_t virt_addr);

/**
 * @brief Полностью сбрасывает неглобальные записи TLB перезаписью регистра CR3.
 */
void vmm_flush_tlb(void);

/**
 * @brief Печатает сводку состояния VMM в последовательный порт.
 */
void vmm_print_summary(void);

#endif /* MONOLITH_MM_VMM_H */
