#include "limine_reqs.h"
#include <stddef.h>

// Маркер начала
__attribute__((used, section(".requests_start_marker")))
volatile LIMINE_REQUESTS_START_MARKER

// Запрос ревизии (volatile — согласовано с limine_reqs.h)
__attribute__((used, section(".requests")))
volatile LIMINE_BASE_REVISION(3)

__attribute__((used, section(".requests")))
volatile struct limine_memmap_request memmap_request = {
    .id       = LIMINE_MEMMAP_REQUEST,
    .revision = 0,       // uint64_t — число, не указатель
    .response = NULL     // указатель
};
// Маркер конца
__attribute__((used, section(".requests_end_marker")))
volatile LIMINE_REQUESTS_END_MARKER