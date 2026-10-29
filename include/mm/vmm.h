#ifndef MONOLITH_MM_VMM_H
#define MONOLITH_MM_VMM_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#define VMM_PAGE_SIZE 4096

#define VMM_FLAG_PRESENT        (1ULL << 0)
#define VMM_FLAG_WRITABLE       (1ULL << 1)
#define VMM_FLAG_USER           (1ULL << 2)
#define VMM_FLAG_WRITE_THROUGH  (1ULL << 3)
#define VMM_FLAG_NO_CACHE       (1ULL << 4)
#define VMM_FLAG_NO_EXECUTE     (1ULL << 63)

typedef struct {
    uint64_t virtual_address;
    uint64_t physical_address;
    uint64_t flags;
} page_mapping_request_t;

void vmm_initialize(void);

uint64_t *vmm_get_kernel_pml4(void);
void vmm_map_page(uint64_t *pml4_table, const page_mapping_request_t *request);
void vmm_unmap_page(uint64_t *pml4_table, uint64_t virtual_address);

#endif /* MONOLITH_MM_VMM_H */
