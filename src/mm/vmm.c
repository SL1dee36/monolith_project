/**
 * @file vmm.c
 * @brief Реализация 4-уровневого менеджера виртуальной памяти (PML4/PDPT/PD/PT) для x86-64.
 *
 * @details
 * Зачем нужен этот файл:
 *   Реализует отображение (`vmm_map_page`), снятие отображения (`vmm_unmap_page`) и
 *   трансляцию (`vmm_virt_to_phys`) виртуальных страниц, а также управление адресными
 *   пространствами. Работает поверх физического аллокатора `pmm_alloc_frame()` и `HHDM`.
 *
 * Как это работает:
 *   - `vmm_init()` считывает текущий физический адрес таблицы PML4 из регистра `CR3`
 *     (настроенной загрузчиком Limine) и сохраняет его как адресное пространство ядра.
 *   - `vmm_map_page()` проходит дерево `PML4 -> PDPT -> PD -> PT`. Если промежуточной
 *     таблицы ещё нет, она «лениво» выделяется через PMM и обнуляется. Если на одном из
 *     шагов не хватило памяти (OOM), функция аккуратно откатывает и освобождает все
 *     таблицы, созданные в рамках этого вызова (без утечек фреймов).
 *   - Для доступа к содержимому таблиц по их физическим адресам используется `phys_to_table()`
 *     через смещение HHDM.
 *   - Если изменяется текущее активное адресное пространство (`space->pml4_phys == CR3`),
 *     для обновлённой страницы вызывается `invlpg`, чтобы сбросить кэш TLB в процессоре.
 *
 * Словарь терминов для разработчика:
 *   - **`invlpg` (Invalidate TLB Entry)**: инструкция x86, удаляющая одну устаревшую
 *     запись трансляции адреса из кэша TLB процессора.
 *   - **Откат при OOM (Rollback)**: освобождение промежуточных таблиц страниц, если
 *     выделение финального уровня не удалось из-за нехватки физической памяти.
 *   - **PML4 / PDPT / PD / PT / CR3 / TLB / HHDM**: см. подробный словарь в `include/mm/vmm.h`.
 */

#include "mm/vmm.h"

#include <stddef.h>

#include "idt/idt.h"
#include "lib/conv.h"
#include "lib/string.h"
#include "mm/memmap.h"
#include "mm/pmm.h"

#define VMM_ENTRIES_PER_TABLE 512ULL
#define VMM_KERNEL_PML4_START 256U
#define VMM_INDEX_MASK 0x1FFULL
#define VMM_PHYS_ADDR_MASK 0x000FFFFFFFFFF000ULL
#define VMM_PTE_FLAGS_MASK 0x8000000000000FFFULL
#define VMM_HUGE_1G_PHYS_MASK 0x000FFFFFC0000000ULL
#define VMM_HUGE_1G_OFF_MASK 0x3FFFFFFFULL
#define VMM_HUGE_2M_PHYS_MASK 0x000FFFFFFFE00000ULL
#define VMM_HUGE_2M_OFF_MASK 0x1FFFFFULL
#define VMM_PAGE_OFF_MASK 0xFFFULL

#ifdef MONOLITH_HOST_TEST
uint64_t vmm_test_read_cr3(void);
void vmm_test_write_cr3(uint64_t val);
void vmm_test_invlpg(uint64_t virt_addr);
#endif

static vmm_status_t vmm_status = VMM_NOT_INITIALIZED;
static uint64_t vmm_hhdm_offset = 0ULL;
static vmm_space_t vmm_kernel_space = {0ULL};

static uint64_t read_cr3(void) {
#ifdef MONOLITH_HOST_TEST
    return vmm_test_read_cr3();
#else
    uint64_t cr3 = 0ULL;
    __asm__ volatile("mov %%cr3, %0" : "=r"(cr3));
    return cr3;
#endif
}

static void write_cr3(uint64_t cr3) {
#ifdef MONOLITH_HOST_TEST
    vmm_test_write_cr3(cr3);
#else
    __asm__ volatile("mov %0, %%cr3" : : "r"(cr3) : "memory");
#endif
}

static bool add_u64_overflow(uint64_t a, uint64_t b, uint64_t *out) {
    if (b > UINT64_MAX - a) {
        return true;
    }
    *out = a + b;
    return false;
}

static bool is_canonical(uint64_t virt_addr) {
    uint64_t top = virt_addr >> 47;
    return top == 0ULL || top == 0x1FFFFULL;
}

static bool is_page_aligned(uint64_t addr) {
    return (addr & VMM_PAGE_OFF_MASK) == 0ULL;
}

static uint64_t *phys_to_table(uint64_t table_phys) {
    uint64_t virt = 0ULL;
    uint64_t virt_end = 0ULL;
    uint64_t aligned_phys = table_phys & VMM_PHYS_ADDR_MASK;
    if (vmm_hhdm_offset == 0ULL || aligned_phys == 0ULL ||
        add_u64_overflow(vmm_hhdm_offset, aligned_phys, &virt) ||
        add_u64_overflow(virt, VMM_PAGE_SIZE, &virt_end)) {
        return NULL;
    }
    return (uint64_t *)(uintptr_t)virt;
}

static size_t pml4_index(uint64_t virt) {
    return (size_t)((virt >> 39) & VMM_INDEX_MASK);
}

static size_t pdpt_index(uint64_t virt) {
    return (size_t)((virt >> 30) & VMM_INDEX_MASK);
}

static size_t pd_index(uint64_t virt) {
    return (size_t)((virt >> 21) & VMM_INDEX_MASK);
}

static size_t pt_index(uint64_t virt) {
    return (size_t)((virt >> 12) & VMM_INDEX_MASK);
}

static vmm_space_t *resolve_space(vmm_space_t *space) {
    return (space != NULL) ? space : &vmm_kernel_space;
}

static const vmm_space_t *resolve_const_space(const vmm_space_t *space) {
    return (space != NULL) ? space : &vmm_kernel_space;
}

static bool is_active_space(const vmm_space_t *space) {
    uint64_t active_pml4 = read_cr3() & VMM_PHYS_ADDR_MASK;
    return space != NULL && space->pml4_phys != 0ULL && space->pml4_phys == active_pml4;
}

static bool table_is_empty(const uint64_t *table) {
    for (size_t i = 0U; i < VMM_ENTRIES_PER_TABLE; i++) {
        if ((table[i] & VMM_PAGE_PRESENT) != 0ULL) {
            return false;
        }
    }
    return true;
}

static bool get_or_alloc_table(uint64_t *parent_entry, uint64_t user_flag, uint64_t **out_table,
                               uint64_t *out_allocated_phys) {
    *out_allocated_phys = 0ULL;

    if ((*parent_entry & VMM_PAGE_PRESENT) != 0ULL) {
        if ((*parent_entry & VMM_PAGE_HUGE) != 0ULL) {
            return false;
        }
        if (user_flag != 0ULL && (*parent_entry & VMM_PAGE_USER) == 0ULL) {
            *parent_entry |= VMM_PAGE_USER;
        }
        uint64_t *existing = phys_to_table(*parent_entry);
        if (existing == NULL) {
            return false;
        }
        *out_table = existing;
        return true;
    }

    uint64_t new_phys = pmm_alloc_frame();
    if (new_phys == 0ULL) {
        return false;
    }

    uint64_t *new_table = phys_to_table(new_phys);
    if (new_table == NULL) {
        (void)pmm_free_frame(new_phys);
        return false;
    }

    (void)kmemset(new_table, 0, (size_t)VMM_PAGE_SIZE);
    *parent_entry = (new_phys & VMM_PHYS_ADDR_MASK) | VMM_PAGE_PRESENT | VMM_PAGE_WRITE | user_flag;
    *out_table = new_table;
    *out_allocated_phys = new_phys;
    return true;
}

vmm_status_t vmm_init(void) {
    if (vmm_status != VMM_NOT_INITIALIZED) {
        return vmm_status;
    }

    if (pmm_get_status() != PMM_OK) {
        vmm_status = VMM_ERR_PMM_NOT_READY;
        return vmm_status;
    }

    uint64_t hhdm_offset = memmap_get_hhdm_offset();
    if (hhdm_offset == 0ULL) {
        vmm_status = VMM_ERR_NO_HHDM;
        return vmm_status;
    }

    uint64_t cr3_phys = read_cr3() & VMM_PHYS_ADDR_MASK;
    if (cr3_phys == 0ULL) {
        vmm_status = VMM_ERR_INVALID_CR3;
        return vmm_status;
    }

    vmm_hhdm_offset = hhdm_offset;
    vmm_kernel_space.pml4_phys = cr3_phys;
    vmm_status = VMM_OK;
    return vmm_status;
}

vmm_status_t vmm_get_status(void) {
    return vmm_status;
}

vmm_space_t *vmm_get_kernel_space(void) {
    if (vmm_status != VMM_OK) {
        return NULL;
    }
    return &vmm_kernel_space;
}

static void destroy_table_recursive(uint64_t table_phys, int level, bool free_leaf_frames) {
    uint64_t *table = phys_to_table(table_phys);
    if (table == NULL) {
        return;
    }

    for (size_t i = 0U; i < (size_t)VMM_ENTRIES_PER_TABLE; ++i) {
        uint64_t entry = table[i];
        if ((entry & VMM_PAGE_PRESENT) == 0ULL) {
            continue;
        }
        if (level == 1) {
            if (free_leaf_frames) {
                (void)pmm_free_frame(entry & VMM_PHYS_ADDR_MASK);
            }
        } else if ((entry & VMM_PAGE_HUGE) == 0ULL) {
            destroy_table_recursive(entry & VMM_PHYS_ADDR_MASK, level - 1, free_leaf_frames);
        }
    }

    (void)pmm_free_frame(table_phys & VMM_PHYS_ADDR_MASK);
}

static void destroy_lower_half(uint64_t pml4_phys, bool free_leaf_frames) {
    uint64_t *pml4 = phys_to_table(pml4_phys);
    if (pml4 != NULL) {
        for (size_t i = 0U; i < VMM_KERNEL_PML4_START; ++i) {
            uint64_t entry = pml4[i];
            if ((entry & VMM_PAGE_PRESENT) != 0ULL) {
                destroy_table_recursive(entry & VMM_PHYS_ADDR_MASK, 3, free_leaf_frames);
                pml4[i] = 0ULL;
            }
        }
    }
    (void)pmm_free_frame(pml4_phys & VMM_PHYS_ADDR_MASK);
}

static bool clone_pt(const uint64_t *src_pt, uint64_t *dst_pt) {
    for (size_t i = 0U; i < (size_t)VMM_ENTRIES_PER_TABLE; ++i) {
        uint64_t entry = src_pt[i];
        if ((entry & VMM_PAGE_PRESENT) == 0ULL) {
            continue;
        }

        const uint64_t *src_page = phys_to_table(entry);
        uint64_t new_phys = pmm_alloc_frame();
        uint64_t *dst_page = (new_phys != 0ULL) ? phys_to_table(new_phys) : NULL;
        if (src_page == NULL || new_phys == 0ULL || dst_page == NULL) {
            if (new_phys != 0ULL) {
                (void)pmm_free_frame(new_phys);
            }
            for (size_t j = 0U; j < i; ++j) {
                if ((dst_pt[j] & VMM_PAGE_PRESENT) != 0ULL) {
                    (void)pmm_free_frame(dst_pt[j] & VMM_PHYS_ADDR_MASK);
                    dst_pt[j] = 0ULL;
                }
            }
            return false;
        }

        (void)kmemcpy(dst_page, src_page, (size_t)VMM_PAGE_SIZE);
        dst_pt[i] = (new_phys & VMM_PHYS_ADDR_MASK) | (entry & VMM_PTE_FLAGS_MASK);
    }
    return true;
}

static bool clone_table_level(const uint64_t *src_table, uint64_t *dst_table, int level) {
    for (size_t i = 0U; i < (size_t)VMM_ENTRIES_PER_TABLE; ++i) {
        uint64_t entry = src_table[i];
        if ((entry & VMM_PAGE_PRESENT) == 0ULL) {
            continue;
        }
        if ((entry & VMM_PAGE_HUGE) != 0ULL) {
            for (size_t j = 0U; j < i; ++j) {
                if ((dst_table[j] & VMM_PAGE_PRESENT) != 0ULL) {
                    destroy_table_recursive(dst_table[j] & VMM_PHYS_ADDR_MASK, level - 1, true);
                    dst_table[j] = 0ULL;
                }
            }
            return false;
        }

        const uint64_t *src_child = phys_to_table(entry);
        uint64_t child_phys = pmm_alloc_frame();
        uint64_t *dst_child = (child_phys != 0ULL) ? phys_to_table(child_phys) : NULL;
        bool ok = false;

        if (src_child != NULL && child_phys != 0ULL && dst_child != NULL) {
            (void)kmemset(dst_child, 0, (size_t)VMM_PAGE_SIZE);
            ok = (level == 2) ? clone_pt(src_child, dst_child)
                              : clone_table_level(src_child, dst_child, level - 1);
        }

        if (!ok) {
            if (child_phys != 0ULL) {
                (void)pmm_free_frame(child_phys);
            }
            for (size_t j = 0U; j < i; ++j) {
                if ((dst_table[j] & VMM_PAGE_PRESENT) != 0ULL) {
                    destroy_table_recursive(dst_table[j] & VMM_PHYS_ADDR_MASK, level - 1, true);
                    dst_table[j] = 0ULL;
                }
            }
            return false;
        }

        dst_table[i] = (child_phys & VMM_PHYS_ADDR_MASK) | (entry & VMM_PTE_FLAGS_MASK);
    }
    return true;
}

bool vmm_create_space(vmm_space_t *out_space) {
    if (vmm_status != VMM_OK || out_space == NULL) {
        return false;
    }

    const uint64_t *kernel_pml4 = phys_to_table(vmm_kernel_space.pml4_phys);
    if (kernel_pml4 == NULL) {
        return false;
    }

    uint64_t new_pml4_phys = pmm_alloc_frame();
    if (new_pml4_phys == 0ULL) {
        return false;
    }

    uint64_t *new_pml4 = phys_to_table(new_pml4_phys);
    if (new_pml4 == NULL) {
        (void)pmm_free_frame(new_pml4_phys);
        return false;
    }

    (void)kmemset(new_pml4, 0, (size_t)VMM_PAGE_SIZE);
    for (size_t i = VMM_KERNEL_PML4_START; i < (size_t)VMM_ENTRIES_PER_TABLE; ++i) {
        new_pml4[i] = kernel_pml4[i];
    }

    out_space->pml4_phys = new_pml4_phys & VMM_PHYS_ADDR_MASK;
    return true;
}

void vmm_destroy_space(vmm_space_t *space) {
    if (vmm_status != VMM_OK || space == NULL || space->pml4_phys == 0ULL) {
        return;
    }
    if (space->pml4_phys == vmm_kernel_space.pml4_phys || is_active_space(space)) {
        return;
    }

    destroy_lower_half(space->pml4_phys, false);
    space->pml4_phys = 0ULL;
}

bool vmm_clone_space(const vmm_space_t *src, vmm_space_t *out_dst) {
    if (vmm_status != VMM_OK || out_dst == NULL) {
        return false;
    }

    const vmm_space_t *source = resolve_const_space(src);
    if (source->pml4_phys == 0ULL) {
        return false;
    }

    const uint64_t *src_pml4 = phys_to_table(source->pml4_phys);
    if (src_pml4 == NULL) {
        return false;
    }

    vmm_space_t dst = {0ULL};
    if (!vmm_create_space(&dst)) {
        return false;
    }

    uint64_t *dst_pml4 = phys_to_table(dst.pml4_phys);
    if (dst_pml4 == NULL) {
        (void)pmm_free_frame(dst.pml4_phys);
        return false;
    }

    for (size_t i = 0U; i < VMM_KERNEL_PML4_START; ++i) {
        uint64_t entry = src_pml4[i];
        if ((entry & VMM_PAGE_PRESENT) == 0ULL) {
            continue;
        }

        const uint64_t *src_pdpt = phys_to_table(entry);
        uint64_t pdpt_phys = pmm_alloc_frame();
        uint64_t *dst_pdpt = (pdpt_phys != 0ULL) ? phys_to_table(pdpt_phys) : NULL;
        bool ok = false;

        if (src_pdpt != NULL && pdpt_phys != 0ULL && dst_pdpt != NULL) {
            (void)kmemset(dst_pdpt, 0, (size_t)VMM_PAGE_SIZE);
            ok = clone_table_level(src_pdpt, dst_pdpt, 3);
        }

        if (!ok) {
            if (pdpt_phys != 0ULL) {
                (void)pmm_free_frame(pdpt_phys);
            }
            destroy_lower_half(dst.pml4_phys, true);
            return false;
        }

        dst_pml4[i] = (pdpt_phys & VMM_PHYS_ADDR_MASK) | (entry & VMM_PTE_FLAGS_MASK);
    }

    *out_dst = dst;
    return true;
}

bool vmm_switch_space(const vmm_space_t *space) {
    if (vmm_status != VMM_OK) {
        return false;
    }

    const vmm_space_t *target = resolve_const_space(space);
    if (target->pml4_phys == 0ULL || !is_page_aligned(target->pml4_phys)) {
        return false;
    }

    uint64_t current_cr3 = read_cr3();
    if ((current_cr3 & VMM_PHYS_ADDR_MASK) != target->pml4_phys) {
        write_cr3((current_cr3 & ~VMM_PHYS_ADDR_MASK) | (target->pml4_phys & VMM_PHYS_ADDR_MASK));
    }
    return true;
}

void vmm_invlpg(uint64_t virt_addr) {
#ifdef MONOLITH_HOST_TEST
    vmm_test_invlpg(virt_addr);
#else
    __asm__ volatile("invlpg (%0)" : : "r"(virt_addr) : "memory");
#endif
}

void vmm_flush_tlb(void) {
    uint64_t cr3 = read_cr3();
    write_cr3(cr3);
}

bool vmm_map_page(vmm_space_t *space, uint64_t virt_addr, uint64_t phys_addr, uint64_t flags) {
    vmm_space_t *target = resolve_space(space);
    if (vmm_status != VMM_OK || target->pml4_phys == 0ULL) {
        return false;
    }
    if (!is_canonical(virt_addr) || !is_page_aligned(virt_addr) || !is_page_aligned(phys_addr)) {
        return false;
    }
    if ((phys_addr & ~VMM_PHYS_ADDR_MASK) != 0ULL) {
        return false;
    }

    uint64_t *pml4 = phys_to_table(target->pml4_phys);
    if (pml4 == NULL) {
        return false;
    }

    uint64_t user_flag = flags & VMM_PAGE_USER;
    size_t i4 = pml4_index(virt_addr);
    size_t i3 = pdpt_index(virt_addr);
    size_t i2 = pd_index(virt_addr);
    size_t i1 = pt_index(virt_addr);

    uint64_t *pdpt = NULL;
    uint64_t *pd = NULL;
    uint64_t *pt = NULL;
    uint64_t alloc_pdpt = 0ULL;
    uint64_t alloc_pd = 0ULL;
    uint64_t alloc_pt = 0ULL;

    if (!get_or_alloc_table(&pml4[i4], user_flag, &pdpt, &alloc_pdpt)) {
        return false;
    }
    if (!get_or_alloc_table(&pdpt[i3], user_flag, &pd, &alloc_pd)) {
        if (alloc_pdpt != 0ULL) {
            pml4[i4] = 0ULL;
            (void)pmm_free_frame(alloc_pdpt);
        }
        return false;
    }
    if (!get_or_alloc_table(&pd[i2], user_flag, &pt, &alloc_pt)) {
        if (alloc_pd != 0ULL) {
            pdpt[i3] = 0ULL;
            (void)pmm_free_frame(alloc_pd);
        }
        if (alloc_pdpt != 0ULL) {
            pml4[i4] = 0ULL;
            (void)pmm_free_frame(alloc_pdpt);
        }
        return false;
    }

    uint64_t clean_flags = (flags & VMM_PTE_FLAGS_MASK & ~VMM_PAGE_HUGE) | VMM_PAGE_PRESENT;
    pt[i1] = (phys_addr & VMM_PHYS_ADDR_MASK) | clean_flags;

    if (is_active_space(target)) {
        vmm_invlpg(virt_addr);
    }
    return true;
}

bool vmm_unmap_page(vmm_space_t *space, uint64_t virt_addr) {
    vmm_space_t *target = resolve_space(space);
    if (vmm_status != VMM_OK || target->pml4_phys == 0ULL) {
        return false;
    }
    if (!is_canonical(virt_addr) || !is_page_aligned(virt_addr)) {
        return false;
    }

    uint64_t *pml4 = phys_to_table(target->pml4_phys);
    if (pml4 == NULL) {
        return false;
    }

    size_t i4 = pml4_index(virt_addr);
    uint64_t pml4e = pml4[i4];
    if ((pml4e & VMM_PAGE_PRESENT) == 0ULL) {
        return false;
    }

    uint64_t *pdpt = phys_to_table(pml4e);
    if (pdpt == NULL) {
        return false;
    }

    size_t i3 = pdpt_index(virt_addr);
    uint64_t pdpte = pdpt[i3];
    if ((pdpte & VMM_PAGE_PRESENT) == 0ULL || (pdpte & VMM_PAGE_HUGE) != 0ULL) {
        return false;
    }

    uint64_t *pd = phys_to_table(pdpte);
    if (pd == NULL) {
        return false;
    }

    size_t i2 = pd_index(virt_addr);
    uint64_t pde = pd[i2];
    if ((pde & VMM_PAGE_PRESENT) == 0ULL || (pde & VMM_PAGE_HUGE) != 0ULL) {
        return false;
    }

    uint64_t *pt = phys_to_table(pde);
    if (pt == NULL) {
        return false;
    }

    size_t i1 = pt_index(virt_addr);
    if ((pt[i1] & VMM_PAGE_PRESENT) == 0ULL) {
        return false;
    }

    pt[i1] = 0ULL;

    /* Сворачиваем опустевшие промежуточные таблицы (PT -> PD -> PDPT), не трогая сам PML4. */
    if (table_is_empty(pt)) {
        pd[i2] = 0ULL;
        (void)pmm_free_frame(pde & VMM_PHYS_ADDR_MASK);

        if (table_is_empty(pd)) {
            pdpt[i3] = 0ULL;
            (void)pmm_free_frame(pdpte & VMM_PHYS_ADDR_MASK);

            if (table_is_empty(pdpt)) {
                pml4[i4] = 0ULL;
                (void)pmm_free_frame(pml4e & VMM_PHYS_ADDR_MASK);
            }
        }
    }

    if (is_active_space(target)) {
        vmm_invlpg(virt_addr);
    }
    return true;
}

bool vmm_virt_to_phys(const vmm_space_t *space, uint64_t virt_addr, uint64_t *out_phys,
                      uint64_t *out_flags) {
    const vmm_space_t *target = resolve_const_space(space);
    if (vmm_status != VMM_OK || target->pml4_phys == 0ULL || !is_canonical(virt_addr)) {
        return false;
    }

    uint64_t *pml4 = phys_to_table(target->pml4_phys);
    if (pml4 == NULL) {
        return false;
    }

    uint64_t pml4e = pml4[pml4_index(virt_addr)];
    if ((pml4e & VMM_PAGE_PRESENT) == 0ULL) {
        return false;
    }

    uint64_t *pdpt = phys_to_table(pml4e);
    if (pdpt == NULL) {
        return false;
    }

    uint64_t pdpte = pdpt[pdpt_index(virt_addr)];
    if ((pdpte & VMM_PAGE_PRESENT) == 0ULL) {
        return false;
    }
    if ((pdpte & VMM_PAGE_HUGE) != 0ULL) {
        if (out_phys != NULL) {
            *out_phys = (pdpte & VMM_HUGE_1G_PHYS_MASK) | (virt_addr & VMM_HUGE_1G_OFF_MASK);
        }
        if (out_flags != NULL) {
            *out_flags = pdpte & VMM_PTE_FLAGS_MASK;
        }
        return true;
    }

    uint64_t *pd = phys_to_table(pdpte);
    if (pd == NULL) {
        return false;
    }

    uint64_t pde = pd[pd_index(virt_addr)];
    if ((pde & VMM_PAGE_PRESENT) == 0ULL) {
        return false;
    }
    if ((pde & VMM_PAGE_HUGE) != 0ULL) {
        if (out_phys != NULL) {
            *out_phys = (pde & VMM_HUGE_2M_PHYS_MASK) | (virt_addr & VMM_HUGE_2M_OFF_MASK);
        }
        if (out_flags != NULL) {
            *out_flags = pde & VMM_PTE_FLAGS_MASK;
        }
        return true;
    }

    uint64_t *pt = phys_to_table(pde);
    if (pt == NULL) {
        return false;
    }

    uint64_t pte = pt[pt_index(virt_addr)];
    if ((pte & VMM_PAGE_PRESENT) == 0ULL) {
        return false;
    }

    if (out_phys != NULL) {
        *out_phys = (pte & VMM_PHYS_ADDR_MASK) | (virt_addr & VMM_PAGE_OFF_MASK);
    }
    if (out_flags != NULL) {
        *out_flags = pte & VMM_PTE_FLAGS_MASK;
    }
    return true;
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

void vmm_print_summary(void) {
    if (vmm_status != VMM_OK) {
        serial_print("[WARN] VMM: unavailable (status=");
        print_u64_dec((uint64_t)vmm_status);
        serial_print(")\n");
        return;
    }

    serial_print("[OK] VMM: pml4=");
    print_u64_hex(vmm_kernel_space.pml4_phys);
    serial_print(", hhdm=");
    print_u64_hex(vmm_hhdm_offset);
    serial_print("\n");
}
