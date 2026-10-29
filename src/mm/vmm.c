#include "mm/vmm.h"
#include "mm/pmm.h"
#include "arch/x86_64/cpu.h"
#include "limine_reqs.h"
#include "lib/string.h"
#include "lib/kprintf.h"
#include "kernel/panic.h"

#define VMM_ENTRY_ADDRESS_MASK 0x000FFFFFFFFFF000ULL

static uint64_t *kernel_pml4_table = NULL;
static uint64_t kernel_pml4_physical_address = 0;

static inline size_t vmm_index(uint64_t virtual_address, uint8_t shift_bits) {
    return (virtual_address >> shift_bits) & 0x1FF;
}

static inline uint64_t *vmm_physical_to_virtual(uint64_t physical_address) {
    return (uint64_t *)(physical_address + limine_get_hhdm_offset());
}

static uint64_t *vmm_obtain_next_level_table(uint64_t *entry_pointer, uint64_t flags) {
    if ((*entry_pointer & VMM_FLAG_PRESENT) == 0) {
        uint64_t new_table_physical = pmm_allocate_frame();
        if (new_table_physical == 0) {
            panic("VMM: Out of memory for page table allocation");
        }
        uint64_t *new_table_virtual = vmm_physical_to_virtual(new_table_physical);
        memset(new_table_virtual, 0, VMM_PAGE_SIZE);

        uint64_t table_flags = VMM_FLAG_PRESENT | VMM_FLAG_WRITABLE | (flags & VMM_FLAG_USER);
        *entry_pointer = new_table_physical | table_flags;
        return new_table_virtual;
    }
    return vmm_physical_to_virtual(*entry_pointer & VMM_ENTRY_ADDRESS_MASK);
}

void vmm_map_page(uint64_t *pml4_table, const page_mapping_request_t *request) {
    uint64_t virt = request->virtual_address;
    uint64_t *pdpt = vmm_obtain_next_level_table(&pml4_table[vmm_index(virt, 39)], request->flags);
    uint64_t *pd   = vmm_obtain_next_level_table(&pdpt[vmm_index(virt, 30)], request->flags);
    uint64_t *pt   = vmm_obtain_next_level_table(&pd[vmm_index(virt, 21)], request->flags);

    pt[vmm_index(virt, 12)] = (request->physical_address & VMM_ENTRY_ADDRESS_MASK) | request->flags;
    cpu_invalidate_page(virt);
}

void vmm_unmap_page(uint64_t *pml4_table, uint64_t virtual_address) {
    uint64_t pml4_entry = pml4_table[vmm_index(virtual_address, 39)];
    if ((pml4_entry & VMM_FLAG_PRESENT) == 0) return;

    uint64_t *pdpt = vmm_physical_to_virtual(pml4_entry & VMM_ENTRY_ADDRESS_MASK);
    uint64_t pdpt_entry = pdpt[vmm_index(virtual_address, 30)];
    if ((pdpt_entry & VMM_FLAG_PRESENT) == 0) return;

    uint64_t *pd = vmm_physical_to_virtual(pdpt_entry & VMM_ENTRY_ADDRESS_MASK);
    uint64_t pd_entry = pd[vmm_index(virtual_address, 21)];
    if ((pd_entry & VMM_FLAG_PRESENT) == 0) return;

    uint64_t *pt = vmm_physical_to_virtual(pd_entry & VMM_ENTRY_ADDRESS_MASK);
    pt[vmm_index(virtual_address, 12)] = 0;
    cpu_invalidate_page(virtual_address);
}

void vmm_initialize(void) {
    kernel_pml4_physical_address = pmm_allocate_frame();
    if (kernel_pml4_physical_address == 0) {
        panic("VMM: Failed to allocate physical frame for kernel PML4");
    }

    kernel_pml4_table = vmm_physical_to_virtual(kernel_pml4_physical_address);
    memset(kernel_pml4_table, 0, VMM_PAGE_SIZE);

    /* Копируем высшую половину ядра и окно HHDM (индексы 256..511) из загрузочных таблиц */
    uint64_t *bootloader_pml4 = vmm_physical_to_virtual(cpu_read_cr3() & VMM_ENTRY_ADDRESS_MASK);
    for (size_t index = 256; index < 512; index++) {
        kernel_pml4_table[index] = bootloader_pml4[index];
    }

    cpu_write_cr3(kernel_pml4_physical_address);
    kprintf("[OK] VMM: 4-level paging initialized, CR3 switched to custom kernel PML4 (%p)\n",
            (void *)kernel_pml4_physical_address);
}

uint64_t *vmm_get_kernel_pml4(void) {
    return kernel_pml4_table;
}
