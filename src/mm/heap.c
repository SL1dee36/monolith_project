#include "mm/heap.h"
#include "mm/pmm.h"
#include "limine_reqs.h"
#include "lib/string.h"
#include "lib/kprintf.h"
#include "kernel/panic.h"

#define HEAP_BUCKETS_COUNT 8
#define HEAP_HEADER_MAGIC 0xCAFEBABE
#define HEAP_PAGE_ALLOCATION_FLAG 0xFFFF

static const size_t bucket_sizes[HEAP_BUCKETS_COUNT] = { 16, 32, 64, 128, 256, 512, 1024, 2048 };

typedef struct free_chunk {
    struct free_chunk *next_chunk;
} free_chunk_t;

typedef struct {
    uint32_t magic_signature;
    uint16_t bucket_identifier;
    uint16_t reserved;
    size_t allocated_size;
} heap_header_t;

static free_chunk_t *bucket_free_lists[HEAP_BUCKETS_COUNT];

static void heap_refill_bucket(size_t bucket_index) {
    uint64_t new_page_physical = pmm_allocate_frame();
    if (new_page_physical == 0) {
        panic("Heap: Out of physical memory to expand slab cache");
    }
    uint8_t *page_memory = (uint8_t *)(new_page_physical + limine_get_hhdm_offset());
    size_t chunk_size = bucket_sizes[bucket_index];
    size_t chunks_in_page = 4096 / chunk_size;

    for (size_t index = 0; index < chunks_in_page; index++) {
        free_chunk_t *chunk = (free_chunk_t *)(page_memory + (index * chunk_size));
        chunk->next_chunk = bucket_free_lists[bucket_index];
        bucket_free_lists[bucket_index] = chunk;
    }
}

static int heap_find_suitable_bucket(size_t total_size) {
    for (size_t index = 0; index < HEAP_BUCKETS_COUNT; index++) {
        if (bucket_sizes[index] >= total_size) {
            return (int)index;
        }
    }
    return -1;
}

void heap_initialize(void) {
    for (size_t index = 0; index < HEAP_BUCKETS_COUNT; index++) {
        bucket_free_lists[index] = NULL;
    }
    kprintf("[OK] Heap: SLAB / Bucket allocator initialized (16B - 2KB slabs)\n");
}

void *kmalloc(size_t byte_count) {
    if (byte_count == 0) return NULL;
    size_t total_bytes = byte_count + sizeof(heap_header_t);
    int bucket = heap_find_suitable_bucket(total_bytes);

    if (bucket >= 0) {
        if (bucket_free_lists[bucket] == NULL) {
            heap_refill_bucket((size_t)bucket);
        }
        heap_header_t *header = (heap_header_t *)bucket_free_lists[bucket];
        bucket_free_lists[bucket] = bucket_free_lists[bucket]->next_chunk;
        header->magic_signature = HEAP_HEADER_MAGIC;
        header->bucket_identifier = (uint16_t)bucket;
        header->allocated_size = byte_count;
        return (void *)((uintptr_t)header + sizeof(heap_header_t));
    }

    size_t pages = (total_bytes + 4095) / 4096;
    uint64_t phys = pmm_allocate_contiguous_frames(pages);
    if (phys == 0) return NULL;

    heap_header_t *header = (heap_header_t *)(phys + limine_get_hhdm_offset());
    header->magic_signature = HEAP_HEADER_MAGIC;
    header->bucket_identifier = HEAP_PAGE_ALLOCATION_FLAG;
    header->allocated_size = pages;
    return (void *)((uintptr_t)header + sizeof(heap_header_t));
}

void kfree(void *memory_pointer) {
    if (memory_pointer == NULL) return;
    heap_header_t *header = (heap_header_t *)((uintptr_t)memory_pointer - sizeof(heap_header_t));
    if (header->magic_signature != HEAP_HEADER_MAGIC) {
        panic("Heap: Memory corruption detected (invalid header signature)");
    }
    if (header->bucket_identifier < HEAP_BUCKETS_COUNT) {
        free_chunk_t *chunk = (free_chunk_t *)header;
        chunk->next_chunk = bucket_free_lists[header->bucket_identifier];
        bucket_free_lists[header->bucket_identifier] = chunk;
        return;
    }
    if (header->bucket_identifier == HEAP_PAGE_ALLOCATION_FLAG) {
        uint64_t phys = (uint64_t)header - limine_get_hhdm_offset();
        pmm_free_contiguous_frames(phys, header->allocated_size);
    }
}

void *kzalloc(size_t byte_count) {
    void *allocated_memory = kmalloc(byte_count);
    if (allocated_memory != NULL) {
        memset(allocated_memory, 0, byte_count);
    }
    return allocated_memory;
}
