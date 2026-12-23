/**
 * @file pmm.c
 * @brief Реализация физического менеджера памяти (Bitmap Allocator) поверх `memmap` и HHDM.
 *
 * @details
 * Зачем нужен этот файл:
 *   Управляет всеми физическими 4 KiB фреймами оперативной памяти: размещает битовую карту
 *   в первом подходящем `USABLE`-регионе, помечает свободные и зарезервированные области,
 *   выделяет фреймы (`pmm_alloc_frame`) и безопасно возвращает их обратно (`pmm_free_frame`).
 *
 * Как это работает:
 *   1. **Инициализация (`pmm_init`)**:
 *      - Вычисляет общее число фреймов до `memmap_get_highest_address()` и размер битовой карты.
 *      - Ищет в карте памяти непрерывный `USABLE`-регион (не пересекающийся с не-usable
 *        областями) и размещает там `pmm_bitmap` через HHDM.
 *      - Изначально помечает ВСЕ фреймы как занятые (`0xFF`), затем освобождает только те
 *        фреймы, которые целиком лежат в `USABLE`-регионах (`mark_region_free`), после чего
 *        повторно резервирует: нулевой фрейм (`frame 0`, чтобы адрес `0` всегда означал
 *        ошибку/NULL), не-usable регионы и саму область битовой карты (`mark_region_used`).
 *   2. **Выделение (`pmm_alloc_frame`)**:
 *      - Начинает поиск с индекса `pmm_next_search_frame` (кольцевой указатель Next-Fit,
 *        чтобы не сканировать занятое начало карты каждый раз с нуля).
 *   3. **Освобождение (`pmm_free_frame`)**:
 *      - Проверяет выравнивание на 4 KiB, границы, запрет освобождения `frame 0` и самой
 *        битовой карты, принадлежность к `USABLE`-памяти и защиту от двойного освобождения.
 *
 * Словарь терминов для разработчика:
 *   - **Next-Fit**: стратегия поиска свободного места, при которой следующий поиск
 *     начинается с позиции, где закончился предыдущий (быстрее, чем First-Fit с нуля).
 *   - **Нулевой фрейм (`0x0`)**: физический адрес `0` зарезервирован как признак ошибки
 *     (`NULL`), поэтому PMM никогда не выдаёт его как валидную память.
 */

#include "mm/pmm.h"

#include <stddef.h>

#include "idt/idt.h"
#include "lib/conv.h"
#include "lib/string.h"
#include "mm/memmap.h"

static uint8_t *pmm_bitmap = NULL;
static uint64_t pmm_bitmap_phys = 0U;
static uint64_t pmm_bitmap_bytes = 0U;
static uint64_t pmm_bitmap_start_frame = 0U;
static uint64_t pmm_bitmap_end_frame = 0U;
static uint64_t pmm_total_frames = 0U;
static uint64_t pmm_free_frames = 0U;
static uint64_t pmm_next_search_frame = 1U;
static pmm_status_t pmm_status = PMM_NOT_INITIALIZED;

static bool add_u64_overflow(uint64_t a, uint64_t b, uint64_t *out) {
    if (b > UINT64_MAX - a) {
        return true;
    }
    *out = a + b;
    return false;
}

static uint64_t ceil_div_u64(uint64_t value, uint64_t divisor) {
    return (value / divisor) + (((value % divisor) != 0U) ? 1U : 0U);
}

static void reset_pmm_state(void) {
    pmm_bitmap = NULL;
    pmm_bitmap_phys = 0U;
    pmm_bitmap_bytes = 0U;
    pmm_bitmap_start_frame = 0U;
    pmm_bitmap_end_frame = 0U;
    pmm_total_frames = 0U;
    pmm_free_frames = 0U;
    pmm_next_search_frame = 1U;
    pmm_status = PMM_NOT_INITIALIZED;
}

static bool bitmap_test(uint64_t frame) {
    return (pmm_bitmap[frame / 8U] & (uint8_t)(1U << (frame % 8U))) != 0U;
}

static void bitmap_set(uint64_t frame) {
    pmm_bitmap[frame / 8U] |= (uint8_t)(1U << (frame % 8U));
}

static void bitmap_clear(uint64_t frame) {
    pmm_bitmap[frame / 8U] &= (uint8_t)~(1U << (frame % 8U));
}

static void mark_region_free(uint64_t base, uint64_t length) {
    if (length == 0U) {
        return;
    }

    uint64_t end = 0U;
    if (add_u64_overflow(base, length, &end)) {
        end = UINT64_MAX;
    }

    /* Освобождаем только целиком попадающие в USABLE-регион 4 KiB фреймы. */
    uint64_t start_frame = ceil_div_u64(base, PMM_PAGE_SIZE);
    uint64_t end_frame = end / PMM_PAGE_SIZE;
    if (end_frame > pmm_total_frames) {
        end_frame = pmm_total_frames;
    }
    if (start_frame >= end_frame) {
        return;
    }

    for (uint64_t frame = start_frame; frame < end_frame; frame++) {
        if (bitmap_test(frame)) {
            bitmap_clear(frame);
            pmm_free_frames++;
        }
    }
}

static void mark_region_used(uint64_t base, uint64_t length) {
    if (length == 0U) {
        return;
    }

    uint64_t end = 0U;
    if (add_u64_overflow(base, length, &end)) {
        end = UINT64_MAX;
    }

    /* Резервируем все 4 KiB фреймы, даже частично пересекающиеся с регионом. */
    uint64_t start_frame = base / PMM_PAGE_SIZE;
    uint64_t end_frame = ceil_div_u64(end, PMM_PAGE_SIZE);
    if (end_frame > pmm_total_frames) {
        end_frame = pmm_total_frames;
    }
    if (start_frame >= end_frame) {
        return;
    }

    for (uint64_t frame = start_frame; frame < end_frame; frame++) {
        if (!bitmap_test(frame)) {
            bitmap_set(frame);
            pmm_free_frames--;
        }
    }
}

static bool region_overlaps_non_usable(uint64_t base, uint64_t end) {
    size_t entry_count = memmap_get_entry_count();
    for (size_t i = 0U; i < entry_count; i++) {
        const memmap_entry_t *entry = memmap_get_entry(i);
        if (entry == NULL || entry->type == MEMMAP_ENTRY_USABLE || entry->length == 0U) {
            continue;
        }

        uint64_t entry_end = 0U;
        if (add_u64_overflow(entry->base, entry->length, &entry_end)) {
            entry_end = UINT64_MAX;
        }

        if (base < entry_end && entry->base < end) {
            return true;
        }
    }
    return false;
}

static bool frame_is_usable_ram(uint64_t phys_addr) {
    uint64_t frame_end = 0U;
    if (add_u64_overflow(phys_addr, PMM_PAGE_SIZE, &frame_end)) {
        return false;
    }

    if (region_overlaps_non_usable(phys_addr, frame_end)) {
        return false;
    }

    size_t entry_count = memmap_get_entry_count();
    for (size_t i = 0U; i < entry_count; i++) {
        const memmap_entry_t *entry = memmap_get_entry(i);
        if (entry == NULL || entry->type != MEMMAP_ENTRY_USABLE || entry->length == 0U) {
            continue;
        }

        uint64_t entry_end = 0U;
        if (add_u64_overflow(entry->base, entry->length, &entry_end)) {
            entry_end = UINT64_MAX;
        }

        if (entry->base <= phys_addr && frame_end <= entry_end) {
            return true;
        }
    }

    return false;
}

static bool find_bitmap_region(uint64_t size, uint64_t *out_base) {
    uint64_t candidate = 0U;
    uint64_t candidate_end = 0U;
    if (memmap_find_free_region(size, PMM_PAGE_SIZE, &candidate) && candidate >= PMM_PAGE_SIZE &&
        !add_u64_overflow(candidate, size, &candidate_end) &&
        !region_overlaps_non_usable(candidate, candidate_end)) {
        *out_base = candidate;
        return true;
    }

    /* Запасной поиск: пропускаем нулевую страницу (phys < PMM_PAGE_SIZE) и non-USABLE области. */
    size_t entry_count = memmap_get_entry_count();
    for (size_t i = 0U; i < entry_count; i++) {
        const memmap_entry_t *entry = memmap_get_entry(i);
        if (entry == NULL || entry->type != MEMMAP_ENTRY_USABLE || entry->length == 0U) {
            continue;
        }

        uint64_t end = 0U;
        if (add_u64_overflow(entry->base, entry->length, &end)) {
            continue;
        }

        uint64_t start = (entry->base < PMM_PAGE_SIZE) ? PMM_PAGE_SIZE : entry->base;
        uint64_t unaligned_start = 0U;
        if (add_u64_overflow(start, PMM_PAGE_SIZE - 1U, &unaligned_start)) {
            continue;
        }

        uint64_t aligned_start = unaligned_start & ~(PMM_PAGE_SIZE - 1U);
        if (end < aligned_start || (end - aligned_start) < size) {
            continue;
        }

        uint64_t region_end = aligned_start + size;
        if (region_overlaps_non_usable(aligned_start, region_end)) {
            continue;
        }

        *out_base = aligned_start;
        return true;
    }

    return false;
}

static bool free_usable_entry_cb(const memmap_entry_t *entry, void *ctx) {
    (void)ctx;
    mark_region_free(entry->base, entry->length);
    return true;
}

pmm_status_t pmm_init(void) {
    if (pmm_status != PMM_NOT_INITIALIZED) {
        return pmm_status;
    }

    if (memmap_get_status() != MEMMAP_OK) {
        pmm_status = PMM_ERR_MEMMAP_NOT_READY;
        return pmm_status;
    }

    uint64_t highest = memmap_get_highest_address();
    uint64_t hhdm_offset = memmap_get_hhdm_offset();
    if (highest == 0U || hhdm_offset == 0U) {
        pmm_status = PMM_ERR_NO_MEMORY;
        return pmm_status;
    }

    uint64_t total_frames = ceil_div_u64(highest, PMM_PAGE_SIZE);
    if (total_frames == 0U) {
        pmm_status = PMM_ERR_NO_MEMORY;
        return pmm_status;
    }

    uint64_t bitmap_bytes = ceil_div_u64(total_frames, 8U);
    uint64_t bitmap_phys = 0U;
    if (!find_bitmap_region(bitmap_bytes, &bitmap_phys)) {
        pmm_status = PMM_ERR_NO_BITMAP_SPACE;
        return pmm_status;
    }

    uint64_t bitmap_virt = 0U;
    uint64_t bitmap_virt_end = 0U;
    if (add_u64_overflow(hhdm_offset, bitmap_phys, &bitmap_virt) ||
        add_u64_overflow(bitmap_virt, bitmap_bytes, &bitmap_virt_end)) {
        pmm_status = PMM_ERR_HHDM_OVERFLOW;
        return pmm_status;
    }

    reset_pmm_state();
    pmm_bitmap = (uint8_t *)(uintptr_t)bitmap_virt;
    pmm_bitmap_phys = bitmap_phys;
    pmm_bitmap_bytes = bitmap_bytes;
    pmm_total_frames = total_frames;
    pmm_bitmap_start_frame = bitmap_phys / PMM_PAGE_SIZE;
    pmm_bitmap_end_frame = ceil_div_u64(bitmap_phys + bitmap_bytes, PMM_PAGE_SIZE);

    /* Сначала помечаем всю память занятой, затем открываем только USABLE-регионы. */
    (void)kmemset(pmm_bitmap, 0xFF, (size_t)pmm_bitmap_bytes);
    (void)memmap_for_each_type(MEMMAP_ENTRY_USABLE, free_usable_entry_cb, NULL);

    /* Резервируем нулевую страницу (0 используется как OOM-индикатор) и сам bitmap. */
    mark_region_used(0U, PMM_PAGE_SIZE);
    mark_region_used(pmm_bitmap_phys, pmm_bitmap_bytes);

    /* Резервируем все не-USABLE регионы (ядро, модули, framebuffer, ACPI и т.д.). */
    size_t entry_count = memmap_get_entry_count();
    for (size_t i = 0U; i < entry_count; i++) {
        const memmap_entry_t *entry = memmap_get_entry(i);
        if (entry != NULL && entry->type != MEMMAP_ENTRY_USABLE) {
            mark_region_used(entry->base, entry->length);
        }
    }

    pmm_status = PMM_OK;
    return pmm_status;
}

pmm_status_t pmm_get_status(void) {
    return pmm_status;
}

static uint64_t scan_range_for_free_frame(uint64_t start_byte, uint64_t end_byte) {
    for (uint64_t byte_idx = start_byte; byte_idx < end_byte; byte_idx++) {
        if (pmm_bitmap[byte_idx] == 0xFFU) {
            continue;
        }
        for (uint64_t bit = 0U; bit < 8U; bit++) {
            uint64_t frame = (byte_idx * 8U) + bit;
            if (frame == 0U || frame >= pmm_total_frames) {
                continue;
            }
            if (!bitmap_test(frame)) {
                return frame;
            }
        }
    }
    return 0U;
}

uint64_t pmm_alloc_frame(void) {
    if (pmm_status != PMM_OK || pmm_free_frames == 0U) {
        return 0U;
    }

    uint64_t start_byte = pmm_next_search_frame / 8U;
    if (start_byte >= pmm_bitmap_bytes) {
        start_byte = 0U;
    }

    uint64_t frame = scan_range_for_free_frame(start_byte, pmm_bitmap_bytes);
    if (frame == 0U && start_byte > 0U) {
        frame = scan_range_for_free_frame(0U, start_byte);
    }
    if (frame == 0U) {
        return 0U;
    }

    bitmap_set(frame);
    pmm_free_frames--;
    pmm_next_search_frame = (frame + 1U < pmm_total_frames) ? (frame + 1U) : 1U;
    return frame * PMM_PAGE_SIZE;
}

bool pmm_free_frame(uint64_t phys_addr) {
    if (pmm_status != PMM_OK || phys_addr == 0U || (phys_addr % PMM_PAGE_SIZE) != 0U) {
        return false;
    }

    uint64_t frame = phys_addr / PMM_PAGE_SIZE;
    if (frame == 0U || frame >= pmm_total_frames) {
        return false;
    }
    if (frame >= pmm_bitmap_start_frame && frame < pmm_bitmap_end_frame) {
        return false;
    }
    if (!frame_is_usable_ram(phys_addr)) {
        return false;
    }
    if (!bitmap_test(frame)) {
        return false;
    }

    bitmap_clear(frame);
    pmm_free_frames++;
    if (frame < pmm_next_search_frame) {
        pmm_next_search_frame = frame;
    }
    return true;
}

uint64_t pmm_get_total_frames(void) {
    return pmm_total_frames;
}

uint64_t pmm_get_free_frames(void) {
    return pmm_free_frames;
}

uint64_t pmm_get_used_frames(void) {
    return pmm_total_frames - pmm_free_frames;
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

void pmm_print_summary(void) {
    if (pmm_status != PMM_OK) {
        serial_print("[WARN] PMM: unavailable (status=");
        print_u64_dec((uint64_t)pmm_status);
        serial_print(")\n");
        return;
    }

    serial_print("[OK] PMM: total=");
    print_u64_dec(pmm_total_frames);
    serial_print(", free=");
    print_u64_dec(pmm_free_frames);
    serial_print(", used=");
    print_u64_dec(pmm_get_used_frames());
    serial_print(", bitmap=");
    print_u64_hex(pmm_bitmap_phys);
    serial_print("\n");
}
