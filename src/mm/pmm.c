#include "mm/pmm.h"
#include "limine_reqs.h"
#include "lib/string.h"
#include "lib/kprintf.h"
#include "kernel/panic.h"

static uint8_t *allocation_bitmap = NULL;
static size_t total_memory_frames = 0;
static size_t free_memory_frames = 0;
static size_t bitmap_byte_size = 0;

static inline void bitmap_set_frame(size_t frame_index) {
    allocation_bitmap[frame_index / 8] |= (uint8_t)(1 << (frame_index % 8));
}

static inline void bitmap_clear_frame(size_t frame_index) {
    allocation_bitmap[frame_index / 8] &= (uint8_t)~(1 << (frame_index % 8));
}

static inline bool bitmap_is_frame_used(size_t frame_index) {
    return (allocation_bitmap[frame_index / 8] & (1 << (frame_index % 8))) != 0;
}

static void pmm_mark_range_used(uint64_t base_address, uint64_t byte_count) {
    size_t start_frame = base_address / PMM_FRAME_SIZE;
    size_t frame_count = (byte_count + PMM_FRAME_SIZE - 1) / PMM_FRAME_SIZE;

    for (size_t index = 0; index < frame_count; index++) {
        size_t current_frame = start_frame + index;
        if (current_frame < total_memory_frames && !bitmap_is_frame_used(current_frame)) {
            bitmap_set_frame(current_frame);
            free_memory_frames--;
        }
    }
}

static void pmm_mark_range_free(uint64_t base_address, uint64_t byte_count) {
    size_t start_frame = base_address / PMM_FRAME_SIZE;
    size_t frame_count = byte_count / PMM_FRAME_SIZE;

    for (size_t index = 0; index < frame_count; index++) {
        size_t current_frame = start_frame + index;
        if (current_frame < total_memory_frames && bitmap_is_frame_used(current_frame)) {
            bitmap_clear_frame(current_frame);
            free_memory_frames++;
        }
    }
}

static uint64_t pmm_find_highest_address(const struct limine_memmap_response *memory_map) {
    uint64_t highest_address = 0;
    for (size_t index = 0; index < memory_map->entry_count; index++) {
        const struct limine_memmap_entry *entry = memory_map->entries[index];
        uint64_t entry_end = entry->base + entry->length;
        if (entry_end > highest_address) {
            highest_address = entry_end;
        }
    }
    return highest_address;
}

static uint64_t pmm_locate_bitmap_storage(const struct limine_memmap_response *map, size_t required_bytes) {
    for (size_t index = 0; index < map->entry_count; index++) {
        const struct limine_memmap_entry *entry = map->entries[index];
        if (entry->type == LIMINE_MEMMAP_USABLE && entry->length >= required_bytes) {
            return entry->base;
        }
    }
    return 0;
}

void pmm_initialize(void) {
    const struct limine_memmap_response *memory_map = limine_get_memmap();
    uint64_t hhdm_offset = limine_get_hhdm_offset();
    if (memory_map == NULL || hhdm_offset == 0) {
        panic("PMM: Limine memmap or HHDM response is missing");
    }

    uint64_t highest_address = pmm_find_highest_address(memory_map);
    total_memory_frames = highest_address / PMM_FRAME_SIZE;
    bitmap_byte_size = (total_memory_frames + 7) / 8;

    uint64_t bitmap_physical_base = pmm_locate_bitmap_storage(memory_map, bitmap_byte_size);
    if (bitmap_physical_base == 0) {
        panic("PMM: Failed to locate continuous memory for bitmap");
    }

    allocation_bitmap = (uint8_t *)(bitmap_physical_base + hhdm_offset);
    memset(allocation_bitmap, 0xFF, bitmap_byte_size);
    free_memory_frames = 0;

    for (size_t index = 0; index < memory_map->entry_count; index++) {
        const struct limine_memmap_entry *entry = memory_map->entries[index];
        if (entry->type == LIMINE_MEMMAP_USABLE) {
            pmm_mark_range_free(entry->base, entry->length);
        }
    }

    /* Резервируем память самого битмапа и нулевую страницу */
    pmm_mark_range_used(bitmap_physical_base, bitmap_byte_size);
    pmm_mark_range_used(0, PMM_FRAME_SIZE);

    kprintf("[OK] PMM: Initialized. Total RAM: %u MB, Free: %u MB\n",
            (total_memory_frames * 4) / 1024,
            (free_memory_frames * 4) / 1024);
}

uint64_t pmm_allocate_frame(void) {
    for (size_t frame_index = 1; frame_index < total_memory_frames; frame_index++) {
        if (!bitmap_is_frame_used(frame_index)) {
            bitmap_set_frame(frame_index);
            free_memory_frames--;
            return (uint64_t)frame_index * PMM_FRAME_SIZE;
        }
    }
    return 0;
}

void pmm_free_frame(uint64_t physical_frame_address) {
    size_t frame_index = physical_frame_address / PMM_FRAME_SIZE;
    if (frame_index > 0 && frame_index < total_memory_frames && bitmap_is_frame_used(frame_index)) {
        bitmap_clear_frame(frame_index);
        free_memory_frames++;
    }
}

uint64_t pmm_allocate_contiguous_frames(size_t frame_count) {
    if (frame_count == 0) {
        return 0;
    }
    size_t consecutive_found = 0;
    size_t start_index = 0;

    for (size_t frame_index = 1; frame_index < total_memory_frames; frame_index++) {
        if (bitmap_is_frame_used(frame_index)) {
            consecutive_found = 0;
            continue;
        }
        if (consecutive_found == 0) {
            start_index = frame_index;
        }
        consecutive_found++;
        if (consecutive_found == frame_count) {
            for (size_t i = 0; i < frame_count; i++) {
                bitmap_set_frame(start_index + i);
            }
            free_memory_frames -= frame_count;
            return (uint64_t)start_index * PMM_FRAME_SIZE;
        }
    }
    return 0;
}

void pmm_free_contiguous_frames(uint64_t physical_address, size_t frame_count) {
    for (size_t i = 0; i < frame_count; i++) {
        pmm_free_frame(physical_address + (i * PMM_FRAME_SIZE));
    }
}

size_t pmm_get_total_frames(void) {
    return total_memory_frames;
}

size_t pmm_get_free_frames(void) {
    return free_memory_frames;
}

size_t pmm_get_used_frames(void) {
    return total_memory_frames - free_memory_frames;
}
