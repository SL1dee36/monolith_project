#include <assert.h>
#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "idt/idt.h"
#include "mm/heap.h"
#include "mm/memmap.h"
#include "mm/pmm.h"

/* --- Мок PMM, HHDM и serial_print для host-тестирования src/mm/heap.c --- */

#define MOCK_FRAME_COUNT 64U

alignas(4096) static uint8_t mock_ram[(MOCK_FRAME_COUNT + 1U) * PMM_PAGE_SIZE];
static bool mock_frame_used[MOCK_FRAME_COUNT];
static uint64_t mock_free_frames = MOCK_FRAME_COUNT;
static pmm_status_t mock_pmm_status = PMM_OK;
static uint64_t mock_hhdm_offset = 0U;
static bool mock_force_non_contiguous = false;

static void mock_reset_pmm(void) {
    memset(mock_ram, 0xCC, sizeof(mock_ram));
    memset(mock_frame_used, 0, sizeof(mock_frame_used));
    mock_free_frames = MOCK_FRAME_COUNT;
    mock_pmm_status = PMM_OK;
    mock_hhdm_offset = (uint64_t)(uintptr_t)mock_ram;
    mock_force_non_contiguous = false;
}

pmm_status_t pmm_get_status(void) {
    return mock_pmm_status;
}

uint64_t memmap_get_hhdm_offset(void) {
    return mock_hhdm_offset;
}

uint64_t pmm_get_free_frames(void) {
    return mock_free_frames;
}

uint64_t pmm_alloc_frame(void) {
    if (mock_pmm_status != PMM_OK || mock_free_frames == 0U) {
        return 0U;
    }

    if (mock_force_non_contiguous) {
        /* Выдаём кадры с шагом 2, чтобы проверить откат крупной аллокации. */
        for (uint64_t i = 0U; i < MOCK_FRAME_COUNT; i += 2U) {
            if (!mock_frame_used[i]) {
                mock_frame_used[i] = true;
                mock_free_frames--;
                return (i + 1U) * PMM_PAGE_SIZE;
            }
        }
        return 0U;
    }

    for (uint64_t i = 0U; i < MOCK_FRAME_COUNT; i++) {
        if (!mock_frame_used[i]) {
            mock_frame_used[i] = true;
            mock_free_frames--;
            return (i + 1U) * PMM_PAGE_SIZE;
        }
    }
    return 0U;
}

bool pmm_free_frame(uint64_t phys_addr) {
    if (phys_addr == 0U || (phys_addr % PMM_PAGE_SIZE) != 0U) {
        return false;
    }
    uint64_t idx = (phys_addr / PMM_PAGE_SIZE) - 1U;
    if (idx >= MOCK_FRAME_COUNT || !mock_frame_used[idx]) {
        return false;
    }
    mock_frame_used[idx] = false;
    mock_free_frames++;
    return true;
}

void serial_print(const char *str) {
    (void)str;
}

/* --- Тесты --- */

static void test_pre_init_guards(void) {
    assert(heap_get_status() == HEAP_NOT_INITIALIZED);
    assert(kmalloc(32) == NULL);
    assert(kzalloc(32) == NULL);
    kfree(NULL);

    heap_stats_t stats;
    assert(!heap_get_stats(&stats));
}

static void test_init_and_basic_alloc_free(void) {
    mock_reset_pmm();
    assert(heap_init() == HEAP_OK);
    assert(heap_init() == HEAP_OK); /* Идемпотентность */
    assert(heap_get_status() == HEAP_OK);
    assert(mock_free_frames == MOCK_FRAME_COUNT - 1U);

    assert(kmalloc(0) == NULL);
    assert(kzalloc(0) == NULL);
    assert(kmalloc(SIZE_MAX) == NULL);
    assert(kmalloc(SIZE_MAX - 8U) == NULL);

    void *a = kmalloc(1);
    void *b = kmalloc(24);
    void *c = kmalloc(100);
    assert(a != NULL && b != NULL && c != NULL);
    assert(((uintptr_t)a % HEAP_ALIGNMENT) == 0U);
    assert(((uintptr_t)b % HEAP_ALIGNMENT) == 0U);
    assert(((uintptr_t)c % HEAP_ALIGNMENT) == 0U);

    memset(a, 0x11, 1);
    memset(b, 0x22, 24);
    memset(c, 0x33, 100);

    heap_stats_t stats;
    assert(heap_get_stats(&stats));
    assert(stats.active_allocations == 3U);
    assert(stats.allocated_bytes == 125U);
    assert(stats.total_pages == 1U);

    /* Проверка отсутствия перекрытия данных */
    assert(((uint8_t *)a)[0] == 0x11);
    for (size_t i = 0; i < 24; i++) {
        assert(((uint8_t *)b)[i] == 0x22);
    }
    for (size_t i = 0; i < 100; i++) {
        assert(((uint8_t *)c)[i] == 0x33);
    }

    /* Освобождение в произвольном порядке (проверка слияния с обеих сторон) */
    kfree(b);
    kfree(a);
    kfree(c);

    assert(heap_get_stats(&stats));
    assert(stats.active_allocations == 0U);
    assert(stats.allocated_bytes == 0U);
    assert(stats.total_pages == 1U);
    assert(stats.free_bytes == 4000U); /* Полное слияние обратно в один блок */
}

static void test_kzalloc_zeroes_dirty_memory(void) {
    uint8_t *dirty = (uint8_t *)kmalloc(256);
    assert(dirty != NULL);
    memset(dirty, 0xA5, 256);
    kfree(dirty);

    uint8_t *clean = (uint8_t *)kzalloc(256);
    assert(clean != NULL);
    assert(((uintptr_t)clean % HEAP_ALIGNMENT) == 0U);
    for (size_t i = 0; i < 256; i++) {
        assert(clean[i] == 0U);
    }
    kfree(clean);
}

static void test_invalid_and_double_free(void) {
    uint8_t *p = (uint8_t *)kmalloc(64);
    assert(p != NULL);

    /* Невыровненный, внутренний и чужой (стековый) указатели должны игнорироваться */
    int stack_var = 42;
    kfree(NULL);
    kfree(p + 1);
    kfree(p + 16);
    kfree(&stack_var);
    kfree((void *)(uintptr_t)0x12340U);

    heap_stats_t stats;
    assert(heap_get_stats(&stats));
    assert(stats.active_allocations == 1U);
    assert(stats.allocated_bytes == 64U);

    kfree(p);
    kfree(p); /* Double-free не должен ломать статистику и список */

    assert(heap_get_stats(&stats));
    assert(stats.active_allocations == 0U);
    assert(stats.allocated_bytes == 0U);
}

static void test_multi_page_small_growth_and_reclaim(void) {
    /* 10 блоков по 1000 байт потребуют несколько 4 KiB страниц PMM. */
    void *ptrs[10];
    for (size_t i = 0; i < 10; i++) {
        ptrs[i] = kmalloc(1000);
        assert(ptrs[i] != NULL);
        memset(ptrs[i], (int)(0x40 + i), 1000);
    }

    heap_stats_t stats;
    assert(heap_get_stats(&stats));
    assert(stats.active_allocations == 10U);
    assert(stats.total_pages >= 3U);

    for (size_t i = 0; i < 10; i++) {
        uint8_t *buf = (uint8_t *)ptrs[i];
        for (size_t j = 0; j < 1000; j++) {
            assert(buf[j] == (uint8_t)(0x40 + i));
        }
        kfree(ptrs[i]);
    }

    /* Все дополнительные страницы должны вернуться в PMM, осталась 1 «тёплая». */
    assert(heap_get_stats(&stats));
    assert(stats.active_allocations == 0U);
    assert(stats.allocated_bytes == 0U);
    assert(stats.total_pages == 1U);
    assert(mock_free_frames == MOCK_FRAME_COUNT - 1U);
}

static void test_large_allocations_and_rollback(void) {
    uint64_t free_before = mock_free_frames;

    uint8_t *big = (uint8_t *)kzalloc(10000);
    assert(big != NULL);
    assert(((uintptr_t)big % HEAP_ALIGNMENT) == 0U);
    for (size_t i = 0; i < 10000; i++) {
        assert(big[i] == 0U);
    }
    memset(big, 0x5A, 10000);

    heap_stats_t stats;
    assert(heap_get_stats(&stats));
    assert(stats.active_allocations == 1U);
    assert(stats.allocated_bytes == 10000U);
    assert(stats.total_pages == 1U + 3U); /* 10000 + 48 = 10048 -> 3 страницы */

    kfree(big);
    kfree(big); /* Double-free крупного блока */
    assert(mock_free_frames == free_before);

    /* При несмежных фреймах крупная аллокация возвращает NULL без утечки фреймов. */
    mock_force_non_contiguous = true;
    assert(kmalloc(9000) == NULL);
    assert(mock_free_frames == free_before);
    mock_force_non_contiguous = false;

    /* Запрос больше доступной памяти возвращает NULL без утечек. */
    assert(kmalloc(MOCK_FRAME_COUNT * PMM_PAGE_SIZE * 2U) == NULL);
    assert(mock_free_frames == free_before);
}

int main(void) {
    test_pre_init_guards();
    test_init_and_basic_alloc_free();
    test_kzalloc_zeroes_dirty_memory();
    test_invalid_and_double_free();
    test_multi_page_small_growth_and_reclaim();
    test_large_allocations_and_rollback();

    printf("[PASS] All kernel heap unit tests passed!\n");
    return 0;
}
