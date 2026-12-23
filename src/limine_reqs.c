#include <stddef.h>
#include "limine_reqs.h"

// Маркер начала
__attribute__((used, section(".requests_start_marker"))) volatile LIMINE_REQUESTS_START_MARKER

    // Запрос ревизии
    __attribute__((used, section(".requests"))) volatile LIMINE_BASE_REVISION(3)

    // Запрос карты памяти Limine
    __attribute__((used, section(".requests"))) volatile struct limine_memmap_request
    limine_memmap_request = {.id = LIMINE_MEMMAP_REQUEST, .revision = 0, .response = NULL};

// Запрос смещения Higher Half Direct Map (HHDM)
__attribute__((used,
               section(".requests"))) volatile struct limine_hhdm_request limine_hhdm_request = {
    .id = LIMINE_HHDM_REQUEST, .revision = 0, .response = NULL};

// Запрос RSDP для поиска таблиц ACPI
__attribute__((used,
               section(".requests"))) volatile struct limine_rsdp_request limine_rsdp_request = {
    .id = LIMINE_RSDP_REQUEST, .revision = 0, .response = NULL};

// Запрос framebuffer Limine
__attribute__((
    used, section(".requests"))) volatile struct limine_framebuffer_request framebuffer_request = {
    .id = LIMINE_FRAMEBUFFER_REQUEST, .revision = 0, .response = NULL};

// Запрос framebuffer.
__attribute__((
    used,
    section(".requests"))) volatile struct limine_framebuffer_request limine_framebuffer_request = {
    .id = LIMINE_FRAMEBUFFER_REQUEST, .revision = 0, .response = NULL};

// Маркер конца
__attribute__((used, section(".requests_end_marker"))) volatile LIMINE_REQUESTS_END_MARKER
