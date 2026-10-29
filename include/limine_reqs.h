#ifndef MONOLITH_LIMINE_REQS_H
#define MONOLITH_LIMINE_REQS_H

#include <limine.h>
#include <stdint.h>
#include <stddef.h>

extern volatile uint64_t limine_base_revision[3];
extern volatile struct limine_memmap_request limine_memmap_request;
extern volatile struct limine_hhdm_request limine_hhdm_request;
extern volatile struct limine_framebuffer_request limine_framebuffer_request;

uint64_t limine_get_hhdm_offset(void);
const struct limine_memmap_response *limine_get_memmap(void);
const struct limine_framebuffer *limine_get_primary_framebuffer(void);

#endif /* MONOLITH_LIMINE_REQS_H */