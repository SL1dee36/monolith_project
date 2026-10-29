#ifndef MONOLITH_MM_PMM_H
#define MONOLITH_MM_PMM_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#define PMM_FRAME_SIZE 4096

void pmm_initialize(void);

uint64_t pmm_allocate_frame(void);
void pmm_free_frame(uint64_t physical_frame_address);

uint64_t pmm_allocate_contiguous_frames(size_t frame_count);
void pmm_free_contiguous_frames(uint64_t physical_address, size_t frame_count);

size_t pmm_get_total_frames(void);
size_t pmm_get_free_frames(void);
size_t pmm_get_used_frames(void);

#endif /* MONOLITH_MM_PMM_H */
