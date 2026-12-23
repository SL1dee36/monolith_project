#ifndef MONOLITH_KERNAL_LIMINE_REQS_H
#define MONOLITH_KERNAL_LIMINE_REQS_H

#include <limine.h>
#include <stdint.h>

// Экспорт переменной ревизии протокола
extern volatile uint64_t limine_base_revision[3];

// Запросы карты памяти, HHDM и framebuffer
extern volatile struct limine_memmap_request limine_memmap_request;
extern volatile struct limine_hhdm_request limine_hhdm_request;
extern volatile struct limine_framebuffer_request framebuffer_request;

extern volatile struct limine_rsdp_request limine_rsdp_request;

extern volatile struct limine_framebuffer_request limine_framebuffer_request;

#endif // MONOLITH_KERNAL_LIMINE_REQS_H
