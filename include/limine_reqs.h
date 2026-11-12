#ifndef MONOLITH_KERNAL_LIMINE_REQS_H
#define MONOLITH_KERNAL_LIMINE_REQS_H

#include <limine.h>
#include <stdint.h>

// Экспорт переменной ревизии протокола
extern volatile uint64_t limine_base_revision[3];
extern volatile struct limine_memmap_request memmap_request;

#endif //LIMINE_REQS_H