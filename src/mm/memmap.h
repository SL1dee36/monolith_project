#ifndef MEMMAP_H
#define MEMMAP_H

#include <stdint.h>

typedef enum {
    MEMMAP_OK = 0,
    MEMMAP_ERR_NO_RESPONSE,
    MEMMAP_ERR_EMPTY
} memmap_status_t;

memmap_status_t memmap_init(void);
uint64_t memmap_get_total_usable(void);
uint64_t memmap_get_total_reclaimable(void);
uint64_t memmap_get_highest_address(void);

#endif