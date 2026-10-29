#include "limine_reqs.h"

__attribute__((used, section(".requests_start_marker")))
volatile LIMINE_REQUESTS_START_MARKER

__attribute__((used, section(".requests")))
volatile LIMINE_BASE_REVISION(3)

__attribute__((used, section(".requests")))
volatile struct limine_memmap_request limine_memmap_request = {
    .id = LIMINE_MEMMAP_REQUEST,
    .revision = 0,
    .response = NULL
};

__attribute__((used, section(".requests")))
volatile struct limine_hhdm_request limine_hhdm_request = {
    .id = LIMINE_HHDM_REQUEST,
    .revision = 0,
    .response = NULL
};

__attribute__((used, section(".requests")))
volatile struct limine_framebuffer_request limine_framebuffer_request = {
    .id = LIMINE_FRAMEBUFFER_REQUEST,
    .revision = 0,
    .response = NULL
};

__attribute__((used, section(".requests_end_marker")))
volatile LIMINE_REQUESTS_END_MARKER

uint64_t limine_get_hhdm_offset(void) {
    if (limine_hhdm_request.response == NULL) {
        return 0;
    }
    return limine_hhdm_request.response->offset;
}

const struct limine_memmap_response *limine_get_memmap(void) {
    return limine_memmap_request.response;
}

const struct limine_framebuffer *limine_get_primary_framebuffer(void) {
    if (limine_framebuffer_request.response == NULL) {
        return NULL;
    }
    if (limine_framebuffer_request.response->framebuffer_count == 0) {
        return NULL;
    }
    return limine_framebuffer_request.response->framebuffers[0];
}