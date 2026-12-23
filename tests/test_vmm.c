#include <assert.h>
#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "idt/idt.h"
#include "mm/memmap.h"
#include "mm/pmm.h"
#include "mm/vmm.h"

/* --- Мок PMM, HHDM, CR3 и TLB для host-тестирования src/mm/vmm.c --- */

#define MOCK_FRAME_COUNT 32U

alignas(4096) static uint8_t mock_ram[(MOCK_FRAME_COUNT + 1U) * VMM_PAGE_SIZE];
static bool mock_frame_used[MOCK_FRAME_COUNT];
static uint64_t mock_free_frames = MOCK_FRAME_COUNT;
static pmm_status_t mock_pmm_status = PMM_OK;
static uint64_t mock_hhdm_offset = 0ULL;
static uint64_t mock_cr3 = 0ULL;
static uint64_t mock_cr3_writes = 0ULL;
static uint64_t mock_invlpg_calls = 0ULL;
static uint64_t mock_last_invlpg_addr = 0ULL;
static uint64_t mock_alloc_limit = UINT64_MAX;
static uint64_t mock_alloc_calls = 0ULL;

uint64_t vmm_test_read_cr3(void);
void vmm_test_write_cr3(uint64_t val);
void vmm_test_invlpg(uint64_t virt_addr);

uint64_t vmm_test_read_cr3(void) {
    return mock_cr3;
}

void vmm_test_write_cr3(uint64_t val) {
    mock_cr3 = val;
    mock_cr3_writes++;
}

void vmm_test_invlpg(uint64_t virt_addr) {
    mock_invlpg_calls++;
    mock_last_invlpg_addr = virt_addr;
}

pmm_status_t pmm_get_status(void) {
    return mock_pmm_status;
}

uint64_t memmap_get_hhdm_offset(void) {
    return mock_hhdm_offset;
}

uint64_t pmm_alloc_frame(void) {
    if (mock_pmm_status != PMM_OK || mock_free_frames == 0ULL ||
        mock_alloc_calls >= mock_alloc_limit) {
        return 0ULL;
    }
    for (uint64_t i = 0ULL; i < MOCK_FRAME_COUNT; i++) {
        if (!mock_frame_used[i]) {
            mock_frame_used[i] = true;
            mock_free_frames--;
            mock_alloc_calls++;
            return (i + 1ULL) * VMM_PAGE_SIZE;
        }
    }
    return 0ULL;
}

bool pmm_free_frame(uint64_t phys_addr) {
    if (phys_addr == 0ULL || (phys_addr % VMM_PAGE_SIZE) != 0ULL) {
        return false;
    }
    uint64_t idx = (phys_addr / VMM_PAGE_SIZE) - 1ULL;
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

static void setup_mock_env(void) {
    memset(mock_ram, 0, sizeof(mock_ram));
    memset(mock_frame_used, 0, sizeof(mock_frame_used));
    mock_free_frames = MOCK_FRAME_COUNT;
    mock_pmm_status = PMM_OK;
    mock_hhdm_offset = (uint64_t)(uintptr_t)mock_ram;
    mock_alloc_limit = UINT64_MAX;
    mock_alloc_calls = 0ULL;
    mock_cr3_writes = 0ULL;
    mock_invlpg_calls = 0ULL;
    mock_last_invlpg_addr = 0ULL;

    /* Выделяем первый фрейм под корневую PML4 ядра */
    mock_cr3 = pmm_alloc_frame();
    assert(mock_cr3 != 0ULL);
    mock_alloc_calls = 0ULL;
}

/* --- Тесты --- */

static void test_pre_init_guards(void) {
    assert(vmm_get_status() == VMM_NOT_INITIALIZED);
    assert(vmm_get_kernel_space() == NULL);
    assert(!vmm_map_page(NULL, 0x1000ULL, 0x2000ULL, VMM_PAGE_WRITE));
    assert(!vmm_unmap_page(NULL, 0x1000ULL));

    uint64_t phys = 0ULL;
    assert(!vmm_virt_to_phys(NULL, 0x1000ULL, &phys, NULL));
}

static void test_init_and_map_unmap_translate(void) {
    setup_mock_env();
    assert(vmm_init() == VMM_OK);
    assert(vmm_init() == VMM_OK);
    assert(vmm_get_status() == VMM_OK);

    vmm_space_t *kspace = vmm_get_kernel_space();
    assert(kspace != NULL);
    assert(kspace->pml4_phys == mock_cr3);

    uint64_t virt = 0xFFFF800000400000ULL;
    uint64_t phys = 0x0000000000123000ULL;
    uint64_t flags = VMM_PAGE_WRITE | VMM_PAGE_NX;

    assert(vmm_map_page(kspace, virt, phys, flags));
    assert(mock_invlpg_calls == 1ULL);
    assert(mock_last_invlpg_addr == virt);

    /* Трансляция с невыровненным смещением внутри 4 KiB страницы */
    uint64_t out_phys = 0ULL;
    uint64_t out_flags = 0ULL;
    assert(vmm_virt_to_phys(kspace, virt + 0x2A8ULL, &out_phys, &out_flags));
    assert(out_phys == phys + 0x2A8ULL);
    assert((out_flags & (VMM_PAGE_PRESENT | VMM_PAGE_WRITE | VMM_PAGE_NX)) ==
           (VMM_PAGE_PRESENT | VMM_PAGE_WRITE | VMM_PAGE_NX));

    /* Снятие отображения и проверка TLB + отсутствия трансляции */
    assert(vmm_unmap_page(kspace, virt));
    assert(mock_invlpg_calls == 2ULL);
    assert(mock_last_invlpg_addr == virt);
    assert(!vmm_virt_to_phys(kspace, virt, &out_phys, &out_flags));
    assert(!vmm_unmap_page(kspace, virt));
}

static void test_validation_and_tlb_flush(void) {
    /* Неканонические и невыровненные адреса отклоняются */
    assert(!vmm_map_page(NULL, 0x0000800000000000ULL, 0x1000ULL, VMM_PAGE_WRITE));
    assert(!vmm_map_page(NULL, 0xFFFF7FFF00000000ULL, 0x1000ULL, VMM_PAGE_WRITE));
    assert(!vmm_map_page(NULL, 0x1234ULL, 0x1000ULL, VMM_PAGE_WRITE));
    assert(!vmm_map_page(NULL, 0x2000ULL, 0x1001ULL, VMM_PAGE_WRITE));
    assert(!vmm_unmap_page(NULL, 0x0000800000000000ULL));
    assert(!vmm_unmap_page(NULL, 0x1234ULL));

    uint64_t phys = 0ULL;
    assert(!vmm_virt_to_phys(NULL, 0x0000800000000000ULL, &phys, NULL));

    uint64_t before_writes = mock_cr3_writes;
    vmm_flush_tlb();
    assert(mock_cr3_writes == before_writes + 1ULL);
}

static void test_oom_rollback_and_inactive_space(void) {
    uint64_t free_before = mock_free_frames;

    /* Разрешаем выделить только 2 таблицы (PDPT и PD), на 3-й (PT) имитируем OOM */
    mock_alloc_calls = 0ULL;
    mock_alloc_limit = 2ULL;
    assert(!vmm_map_page(NULL, 0x0000400000000000ULL, 0x5000ULL, VMM_PAGE_WRITE));
    assert(mock_free_frames == free_before); /* Ни один фрейм не утёк */
    mock_alloc_limit = UINT64_MAX;

    /* Неактивное адресное пространство не вызывает invlpg */
    uint64_t other_pml4 = pmm_alloc_frame();
    assert(other_pml4 != 0ULL);
    memset((void *)(uintptr_t)(mock_hhdm_offset + other_pml4), 0, VMM_PAGE_SIZE);
    vmm_space_t other_space = {.pml4_phys = other_pml4};

    uint64_t invlpg_before = mock_invlpg_calls;
    uint64_t other_free_before = mock_free_frames;
    assert(vmm_map_page(&other_space, 0x400000ULL, 0x9000ULL, VMM_PAGE_USER | VMM_PAGE_WRITE));
    assert(mock_invlpg_calls == invlpg_before);
    assert(mock_free_frames == other_free_before - 3ULL);

    uint64_t out_phys = 0ULL;
    uint64_t out_flags = 0ULL;
    assert(vmm_virt_to_phys(&other_space, 0x400000ULL, &out_phys, &out_flags));
    assert(out_phys == 0x9000ULL);
    assert((out_flags & VMM_PAGE_USER) != 0ULL);

    assert(vmm_unmap_page(&other_space, 0x400000ULL));
    assert(mock_invlpg_calls == invlpg_before);
    assert(mock_free_frames == other_free_before); /* Пустые PT/PD/PDPT свернулись обратно в PMM */
}

int main(void) {
    test_pre_init_guards();
    test_init_and_map_unmap_translate();
    test_validation_and_tlb_flush();
    test_oom_rollback_and_inactive_space();

    printf("[PASS] All VMM unit tests passed!\n");
    return 0;
}
