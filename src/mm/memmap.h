#ifndef MEMMAP_H
#define MEMMAP_H

#include <stdint.h>

void memmap_init(void);
uint64_t memmap_get_total_usable(void);
uint64_t memmap_get_highest_address(void);

#endif