#include "memmap.h"
#include "limine_reqs.h"
#include <limine.h>

static uint64_t total_usable = 0;
static uint64_t total_reclaimable = 0;
static uint64_t highest_address = 0;
static int initialized = 0;
static memmap_status_t last_status = MEMMAP_ERR_NO_RESPONSE;

memmap_status_t memmap_init(void) {
    if (initialized) {
        return last_status;
    }

    struct limine_memmap_response *resp = memmap_request.response;
    if (!resp) {
        last_status = MEMMAP_ERR_NO_RESPONSE;
        return last_status;
    }

    if (resp->entry_count == 0) {
        last_status = MEMMAP_ERR_EMPTY;
        return last_status;
    }

    total_usable = 0;
    total_reclaimable = 0;
    highest_address = 0;

    for (uint64_t i = 0; i < resp->entry_count; i++) {
        struct limine_memmap_entry *entry = resp->entries[i];
        if (!entry) {
            continue;
        }

        if (entry->type == LIMINE_MEMMAP_USABLE) {
            total_usable += entry->length;
        } else if (entry->type == LIMINE_MEMMAP_BOOTLOADER_RECLAIMABLE) {
            total_reclaimable += entry->length;
        }

        uint64_t end = entry->base + entry->length;
        if (end > highest_address) {
            highest_address = end;
        }
    }

    initialized = 1;
    last_status = MEMMAP_OK;
    return last_status;
}

uint64_t memmap_get_total_usable(void) {
    if (!initialized) {
        memmap_init();
    }
    return total_usable;
}

uint64_t memmap_get_total_reclaimable(void) {
    if (!initialized) {
        memmap_init();
    }
    return total_reclaimable;
}

uint64_t memmap_get_highest_address(void) {
    if (!initialized) {
        memmap_init();
    }
    return highest_address;
}