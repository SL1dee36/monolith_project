#include "memmap.h"
#include <limine.h>

#define LIMINE_MEMMAP_USABLE                 0
#define LIMINE_MEMMAP_BOOTLOADER_RECLAIMABLE 5

__attribute__((used, section(".requests")))
static volatile struct limine_memmap_request memmap_request = {
    .id = { 0xc7b1dd30df4c8b88, 0x0a82e883a194f07b,
            0x67cf3d9d378a806f, 0xe304acdfc50c3c62 },
    .revision = 0,
    .response = 0
};

static uint64_t total_usable = 0;
static uint64_t highest_address = 0;
static int initialized = 0;

static void parse_entries(void) {
    struct limine_memmap_response *resp = memmap_request.response;
    if (!resp) {
        return;
    }

    total_usable = 0;
    highest_address = 0;

    for (uint64_t i = 0; i < resp->entry_count; i++) {
        struct limine_memmap_entry *entry = resp->entries[i];
        if (!entry) {
            continue;
        }

        if (entry->type == LIMINE_MEMMAP_USABLE ||
            entry->type == LIMINE_MEMMAP_BOOTLOADER_RECLAIMABLE) {
            total_usable += entry->length;
        }

        uint64_t end = entry->base + entry->length;
        if (end > highest_address) {
            highest_address = end;
        }
    }

    initialized = 1;
}

void memmap_init(void) {
    if (initialized) {
        return;
    }
    parse_entries();
}

uint64_t memmap_get_total_usable(void) {
    if (!initialized) {
        memmap_init();
    }
    return total_usable;
}

uint64_t memmap_get_highest_address(void) {
    if (!initialized) {
        memmap_init();
    }
    return highest_address;
}