/**
 * @file heap.c
 * @brief Реализация динамического аллокатора кучи ядра (`kmalloc`, `kzalloc`, `kfree`).
 *
 * @details
 * Зачем нужен этот файл:
 *   Реализует безопасное выделение и освобождение памяти произвольного размера в ядре:
 *   управляет двусвязными списками страниц малых блоков (`heap_page_t`), самих блоков
 *   (`heap_block_t`) и крупных аллокаций (`heap_large_t`).
 *
 * Как это работает:
 *   - **Малые блоки**: каждая 4 KiB страница кучи начинается с заголовка `heap_page_t`,
 *     за которым идёт цепочка блоков `heap_block_t`. При `kmalloc()` ищется свободный блок
 *     достаточного размера (First-Fit); если он заметно больше запроса, остаток
 *     отщепляется в новый свободный блок (splitting). При `kfree()` блок помечается
 *     свободным и сливается с соседними свободными блоками (coalescing); если вся
 *     дополнительная страница стала пустой, она возвращается в PMM.
 *   - **Защита целостности**: каждый заголовок содержит «магическое число» (`HEAP_PAGE_MAGIC`,
 *     `HEAP_BLOCK_MAGIC_USED`, `HEAP_BLOCK_MAGIC_FREE`, `HEAP_LARGE_MAGIC`). Это позволяет
 *     `kfree()` мгновенно распознавать и безопасно игнорировать чужие указатели,
 *     повреждённые адреса и повторное освобождение (double-free).
 *   - **Потокобезопасность (Interrupt Safety)**: операции с кучей защищены критической
 *     секцией `heap_lock()` / `heap_unlock()` (сохранение `IF` + `cli`, восстановление `IF`),
 *     чтобы обработчик прерывания не повредил списки блоков.
 *
 * Словарь терминов для разработчика:
 *   - **Magic number (Магическое число)**: уникальная 64-битная константа-метка в заголовке
 *     структуры (например, `0x4D4F4E4F55534544` = `"MONOUSED"` в ASCII), используемая для
 *     проверки того, что по указателю действительно лежит валидный заголовок кучи.
 *   - **Splitting / Coalescing**: разбиение большого свободного блока на два при выделении
 *     и слияние соседних свободных блоков при освобождении.
 */

#include "mm/heap.h"

#include "idt/idt.h"
#include "lib/conv.h"
#include "lib/string.h"
#include "mm/memmap.h"
#include "mm/pmm.h"

#define HEAP_PAGE_MAGIC 0x4D4F4E4F50414745ULL
#define HEAP_BLOCK_MAGIC_USED 0x4D4F4E4F55534544ULL
#define HEAP_BLOCK_MAGIC_FREE 0x4D4F4E4F46524545ULL
#define HEAP_LARGE_MAGIC 0x4D4F4E4F4C415247ULL

typedef struct heap_page heap_page_t;
typedef struct heap_block heap_block_t;
typedef struct heap_large heap_large_t;

struct heap_page {
    uint64_t magic;
    uint64_t phys_addr;
    heap_page_t *prev;
    heap_page_t *next;
    heap_block_t *first_block;
    uint32_t used_blocks;
    uint32_t reserved;
};

struct heap_block {
    uint64_t magic;
    heap_page_t *page;
    heap_block_t *prev;
    heap_block_t *next;
    size_t size;
    size_t requested_size;
};

struct heap_large {
    uint64_t magic;
    uint64_t phys_addr;
    heap_large_t *prev;
    heap_large_t *next;
    uint64_t page_count;
    size_t requested_size;
};

_Static_assert((sizeof(heap_page_t) % HEAP_ALIGNMENT) == 0U, "heap_page_t alignment mismatch");
_Static_assert((sizeof(heap_block_t) % HEAP_ALIGNMENT) == 0U, "heap_block_t alignment mismatch");
_Static_assert((sizeof(heap_large_t) % HEAP_ALIGNMENT) == 0U, "heap_large_t alignment mismatch");

#define HEAP_SMALL_MAX_SIZE ((size_t)(PMM_PAGE_SIZE - sizeof(heap_page_t) - sizeof(heap_block_t)))

static heap_status_t heap_status = HEAP_NOT_INITIALIZED;
static uint64_t heap_hhdm_offset = 0U;
static heap_page_t *heap_pages_head = NULL;
static heap_large_t *heap_large_head = NULL;
static uint64_t heap_small_page_count = 0U;
static uint64_t heap_total_pages = 0U;
static uint64_t heap_active_allocations = 0U;
static uint64_t heap_allocated_bytes = 0U;
static uint64_t heap_free_bytes = 0U;

#ifdef MONOLITH_HOST_TEST
static bool heap_lock(void) {
    return false;
}

static void heap_unlock(bool was_enabled) {
    (void)was_enabled;
}
#else
static bool heap_lock(void) {
    bool was_enabled = interrupts_are_enabled();
    interrupts_disable();
    return was_enabled;
}

static void heap_unlock(bool was_enabled) {
    if (was_enabled) {
        interrupts_enable();
    }
}
#endif

static bool add_u64_overflow(uint64_t a, uint64_t b, uint64_t *out) {
    if (b > UINT64_MAX - a) {
        return true;
    }
    *out = a + b;
    return false;
}

static bool add_size_overflow(size_t a, size_t b, size_t *out) {
    if (b > SIZE_MAX - a) {
        return true;
    }
    *out = a + b;
    return false;
}

static bool align_up_size(size_t value, size_t *out) {
    size_t sum = 0U;
    if (add_size_overflow(value, HEAP_ALIGNMENT - 1U, &sum)) {
        return false;
    }
    *out = sum & ~(size_t)(HEAP_ALIGNMENT - 1U);
    return true;
}

static uint64_t ceil_div_u64(uint64_t value, uint64_t divisor) {
    return (value / divisor) + (((value % divisor) != 0U) ? 1U : 0U);
}

static bool phys_to_virt(uint64_t phys, uint64_t span_bytes, uintptr_t *out_virt) {
    uint64_t virt = 0U;
    uint64_t virt_end = 0U;
    if (heap_hhdm_offset == 0U || add_u64_overflow(heap_hhdm_offset, phys, &virt) ||
        add_u64_overflow(virt, span_bytes, &virt_end)) {
        return false;
    }
    *out_virt = (uintptr_t)virt;
    return true;
}

static void reset_heap_state(void) {
    heap_status = HEAP_NOT_INITIALIZED;
    heap_hhdm_offset = 0U;
    heap_pages_head = NULL;
    heap_large_head = NULL;
    heap_small_page_count = 0U;
    heap_total_pages = 0U;
    heap_active_allocations = 0U;
    heap_allocated_bytes = 0U;
    heap_free_bytes = 0U;
}

static heap_page_t *heap_alloc_small_page(void) {
    uint64_t phys = pmm_alloc_frame();
    if (phys == 0U) {
        return NULL;
    }

    uintptr_t page_virt = 0U;
    if (!phys_to_virt(phys, PMM_PAGE_SIZE, &page_virt)) {
        (void)pmm_free_frame(phys);
        return NULL;
    }

    heap_page_t *page = (heap_page_t *)page_virt;
    heap_block_t *block = (heap_block_t *)(page_virt + sizeof(heap_page_t));

    page->magic = HEAP_PAGE_MAGIC;
    page->phys_addr = phys;
    page->prev = NULL;
    page->next = heap_pages_head;
    page->first_block = block;
    page->used_blocks = 0U;
    page->reserved = 0U;

    block->magic = HEAP_BLOCK_MAGIC_FREE;
    block->page = page;
    block->prev = NULL;
    block->next = NULL;
    block->size = HEAP_SMALL_MAX_SIZE;
    block->requested_size = 0U;

    if (heap_pages_head != NULL) {
        heap_pages_head->prev = page;
    }
    heap_pages_head = page;
    heap_small_page_count++;
    heap_total_pages++;
    heap_free_bytes += HEAP_SMALL_MAX_SIZE;
    return page;
}

static void heap_release_small_page(heap_page_t *page) {
    if (page->prev != NULL) {
        page->prev->next = page->next;
    } else {
        heap_pages_head = page->next;
    }
    if (page->next != NULL) {
        page->next->prev = page->prev;
    }

    uint64_t phys = page->phys_addr;
    page->magic = 0U;
    if (page->first_block != NULL) {
        page->first_block->magic = 0U;
    }

    heap_small_page_count--;
    heap_total_pages--;
    heap_free_bytes -= HEAP_SMALL_MAX_SIZE;
    (void)pmm_free_frame(phys);
}

static void *heap_claim_block(heap_block_t *block, size_t aligned_size, size_t requested_size) {
    size_t min_split_threshold = 0U;
    if (!add_size_overflow(aligned_size, sizeof(heap_block_t) + HEAP_ALIGNMENT,
                           &min_split_threshold) &&
        block->size >= min_split_threshold) {
        uintptr_t split_addr = (uintptr_t)block + sizeof(heap_block_t) + aligned_size;
        heap_block_t *remainder = (heap_block_t *)split_addr;

        remainder->magic = HEAP_BLOCK_MAGIC_FREE;
        remainder->page = block->page;
        remainder->prev = block;
        remainder->next = block->next;
        remainder->size = block->size - aligned_size - sizeof(heap_block_t);
        remainder->requested_size = 0U;

        if (block->next != NULL) {
            block->next->prev = remainder;
        }
        block->next = remainder;
        block->size = aligned_size;
        heap_free_bytes -= (aligned_size + sizeof(heap_block_t));
    } else {
        heap_free_bytes -= block->size;
    }

    block->magic = HEAP_BLOCK_MAGIC_USED;
    block->requested_size = requested_size;
    block->page->used_blocks++;
    heap_active_allocations++;
    heap_allocated_bytes += (uint64_t)requested_size;

    return (void *)((uintptr_t)block + sizeof(heap_block_t));
}

static void *heap_alloc_small_locked(size_t aligned_size, size_t requested_size) {
    for (heap_page_t *page = heap_pages_head; page != NULL; page = page->next) {
        for (heap_block_t *block = page->first_block; block != NULL; block = block->next) {
            if (block->magic == HEAP_BLOCK_MAGIC_FREE && block->size >= aligned_size) {
                return heap_claim_block(block, aligned_size, requested_size);
            }
        }
    }

    heap_page_t *new_page = heap_alloc_small_page();
    if (new_page == NULL) {
        return NULL;
    }
    return heap_claim_block(new_page->first_block, aligned_size, requested_size);
}

static void free_contiguous_frames(uint64_t first_phys, uint64_t count) {
    for (uint64_t i = 0U; i < count; i++) {
        (void)pmm_free_frame(first_phys + (i * PMM_PAGE_SIZE));
    }
}

static void *heap_alloc_large_locked(size_t requested_size) {
    size_t total_bytes = 0U;
    if (add_size_overflow(requested_size, sizeof(heap_large_t), &total_bytes)) {
        return NULL;
    }

    uint64_t pages_needed = ceil_div_u64((uint64_t)total_bytes, PMM_PAGE_SIZE);
    if (pages_needed == 0U || pages_needed > pmm_get_free_frames()) {
        return NULL;
    }

    uint64_t first_phys = pmm_alloc_frame();
    if (first_phys == 0U) {
        return NULL;
    }

    uint64_t acquired = 1U;
    while (acquired < pages_needed) {
        uint64_t expected_phys = 0U;
        if (add_u64_overflow(first_phys, acquired * PMM_PAGE_SIZE, &expected_phys)) {
            free_contiguous_frames(first_phys, acquired);
            return NULL;
        }

        uint64_t next_phys = pmm_alloc_frame();
        if (next_phys == 0U) {
            free_contiguous_frames(first_phys, acquired);
            return NULL;
        }
        if (next_phys != expected_phys) {
            (void)pmm_free_frame(next_phys);
            free_contiguous_frames(first_phys, acquired);
            return NULL;
        }
        acquired++;
    }

    uint64_t span_bytes = pages_needed * PMM_PAGE_SIZE;
    uintptr_t large_virt = 0U;
    if (!phys_to_virt(first_phys, span_bytes, &large_virt)) {
        free_contiguous_frames(first_phys, pages_needed);
        return NULL;
    }

    heap_large_t *large = (heap_large_t *)large_virt;
    large->magic = HEAP_LARGE_MAGIC;
    large->phys_addr = first_phys;
    large->prev = NULL;
    large->next = heap_large_head;
    large->page_count = pages_needed;
    large->requested_size = requested_size;

    if (heap_large_head != NULL) {
        heap_large_head->prev = large;
    }
    heap_large_head = large;
    heap_total_pages += pages_needed;
    heap_active_allocations++;
    heap_allocated_bytes += (uint64_t)requested_size;

    return (void *)(large_virt + sizeof(heap_large_t));
}

static void heap_coalesce_block(heap_block_t *block) {
    if (block->next != NULL && block->next->magic == HEAP_BLOCK_MAGIC_FREE) {
        heap_block_t *next = block->next;
        block->size += sizeof(heap_block_t) + next->size;
        block->next = next->next;
        if (next->next != NULL) {
            next->next->prev = block;
        }
        next->magic = 0U;
        heap_free_bytes += sizeof(heap_block_t);
    }

    if (block->prev != NULL && block->prev->magic == HEAP_BLOCK_MAGIC_FREE) {
        heap_block_t *prev = block->prev;
        prev->size += sizeof(heap_block_t) + block->size;
        prev->next = block->next;
        if (block->next != NULL) {
            block->next->prev = prev;
        }
        block->magic = 0U;
        heap_free_bytes += sizeof(heap_block_t);
    }
}

static bool heap_free_small_locked(uintptr_t ptr_addr) {
    for (heap_page_t *page = heap_pages_head; page != NULL; page = page->next) {
        uintptr_t page_start = (uintptr_t)page;
        uintptr_t payload_min = page_start + sizeof(heap_page_t) + sizeof(heap_block_t);
        uintptr_t page_end = page_start + PMM_PAGE_SIZE;
        if (ptr_addr < payload_min || ptr_addr >= page_end) {
            continue;
        }

        for (heap_block_t *block = page->first_block; block != NULL; block = block->next) {
            uintptr_t block_payload = (uintptr_t)block + sizeof(heap_block_t);
            if (block_payload != ptr_addr) {
                continue;
            }
            if (block->magic != HEAP_BLOCK_MAGIC_USED) {
                return true;
            }

            block->magic = HEAP_BLOCK_MAGIC_FREE;
            heap_allocated_bytes -= (uint64_t)block->requested_size;
            block->requested_size = 0U;
            heap_active_allocations--;
            heap_free_bytes += block->size;
            page->used_blocks--;

            heap_coalesce_block(block);

            /* Оставляем одну «тёплую» страницу, остальные пустые возвращаем в PMM. */
            if (page->used_blocks == 0U && heap_small_page_count > 1U) {
                heap_release_small_page(page);
            }
            return true;
        }

        return true;
    }

    return false;
}

static void heap_free_large_locked(uintptr_t ptr_addr) {
    for (heap_large_t *large = heap_large_head; large != NULL; large = large->next) {
        uintptr_t payload_addr = (uintptr_t)large + sizeof(heap_large_t);
        if (payload_addr != ptr_addr) {
            continue;
        }
        if (large->magic != HEAP_LARGE_MAGIC) {
            return;
        }

        if (large->prev != NULL) {
            large->prev->next = large->next;
        } else {
            heap_large_head = large->next;
        }
        if (large->next != NULL) {
            large->next->prev = large->prev;
        }

        uint64_t first_phys = large->phys_addr;
        uint64_t page_count = large->page_count;
        size_t requested = large->requested_size;
        large->magic = 0U;

        heap_total_pages -= page_count;
        heap_active_allocations--;
        heap_allocated_bytes -= (uint64_t)requested;

        free_contiguous_frames(first_phys, page_count);
        return;
    }
}

heap_status_t heap_init(void) {
    bool irq_state = heap_lock();
    if (heap_status != HEAP_NOT_INITIALIZED) {
        heap_status_t cached = heap_status;
        heap_unlock(irq_state);
        return cached;
    }

    if (pmm_get_status() != PMM_OK) {
        heap_status = HEAP_ERR_PMM_NOT_READY;
        heap_unlock(irq_state);
        return heap_status;
    }

    uint64_t hhdm_offset = memmap_get_hhdm_offset();
    if (hhdm_offset == 0U) {
        heap_status = HEAP_ERR_NO_HHDM;
        heap_unlock(irq_state);
        return heap_status;
    }

    reset_heap_state();
    heap_hhdm_offset = hhdm_offset;

    if (heap_alloc_small_page() == NULL) {
        reset_heap_state();
        heap_status = HEAP_ERR_OUT_OF_MEMORY;
        heap_unlock(irq_state);
        return heap_status;
    }

    heap_status = HEAP_OK;
    heap_unlock(irq_state);
    return heap_status;
}

heap_status_t heap_get_status(void) {
    return heap_status;
}

void *kmalloc(size_t size) {
    if (size == 0U) {
        return NULL;
    }

    bool irq_state = heap_lock();
    if (heap_status != HEAP_OK) {
        heap_unlock(irq_state);
        return NULL;
    }

    size_t aligned_size = 0U;
    if (!align_up_size(size, &aligned_size)) {
        heap_unlock(irq_state);
        return NULL;
    }

    void *ptr = NULL;
    if (aligned_size <= HEAP_SMALL_MAX_SIZE) {
        ptr = heap_alloc_small_locked(aligned_size, size);
    } else {
        ptr = heap_alloc_large_locked(size);
    }

    heap_unlock(irq_state);
    return ptr;
}

void *kzalloc(size_t size) {
    void *ptr = kmalloc(size);
    if (ptr == NULL) {
        return NULL;
    }
    (void)kmemset(ptr, 0, size);
    return ptr;
}

void kfree(void *ptr) {
    if (ptr == NULL) {
        return;
    }

    uintptr_t ptr_addr = (uintptr_t)ptr;
    if ((ptr_addr % HEAP_ALIGNMENT) != 0U) {
        return;
    }

    bool irq_state = heap_lock();
    if (heap_status != HEAP_OK) {
        heap_unlock(irq_state);
        return;
    }

    if (!heap_free_small_locked(ptr_addr)) {
        heap_free_large_locked(ptr_addr);
    }

    heap_unlock(irq_state);
}

bool heap_get_stats(heap_stats_t *out) {
    if (out == NULL) {
        return false;
    }

    bool irq_state = heap_lock();
    if (heap_status != HEAP_OK) {
        heap_unlock(irq_state);
        return false;
    }

    out->total_pages = heap_total_pages;
    out->active_allocations = heap_active_allocations;
    out->allocated_bytes = heap_allocated_bytes;
    out->free_bytes = heap_free_bytes;
    heap_unlock(irq_state);
    return true;
}

static void print_u64_dec(uint64_t value) {
    char buf[CONV_DEC_STR_MAX];
    if (conv_u64_to_dec(value, buf, sizeof(buf)) > 0U) {
        serial_print(buf);
    }
}

void heap_print_summary(void) {
    heap_stats_t stats;
    if (!heap_get_stats(&stats)) {
        serial_print("[WARN] HEAP: unavailable (status=");
        print_u64_dec((uint64_t)heap_status);
        serial_print(")\n");
        return;
    }

    serial_print("[OK] HEAP: pages=");
    print_u64_dec(stats.total_pages);
    serial_print(", allocs=");
    print_u64_dec(stats.active_allocations);
    serial_print(", used=");
    print_u64_dec(stats.allocated_bytes);
    serial_print("B, free=");
    print_u64_dec(stats.free_bytes);
    serial_print("B\n");
}
