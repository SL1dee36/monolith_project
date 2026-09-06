#include <stdint.h>
#include <stddef.h>
#include "limine.h"
#include "serial.h"
#include "framebuffer.h"

// Tell Limine what revision of the protocol we support
__attribute__((used, section(".requests_start_marker")))
static volatile LIMINE_REQUESTS_START_MARKER;

__attribute__((used, section(".requests")))
static volatile LIMINE_BASE_REVISION(2);

__attribute__((used, section(".requests")))
static volatile struct limine_framebuffer_request fb_req = {
    .id = LIMINE_FRAMEBUFFER_REQUEST,
    .revision = 0
};

__attribute__((used, section(".requests")))
static volatile struct limine_hhdm_request hhdm_req = {
    .id = LIMINE_HHDM_REQUEST,
    .revision = 0
};

__attribute__((used, section(".requests")))
static volatile struct limine_memmap_request memmap_req = {
    .id = LIMINE_MEMMAP_REQUEST,
    .revision = 0
};

__attribute__((used, section(".requests_end_marker")))
static volatile LIMINE_REQUESTS_END_MARKER;

/**
 * Kernel entry point called by Limine bootloader
 */
void kmain(void) {
    // 1. Initialize Serial Port COM1 (0x3F8) for early debug logs
    serial_init();

    serial_print("\n");
    serial_print("====================================================\n");
    serial_print("       MonolithOS Kernel v0.1.0 (x86_64)            \n");
    serial_print("       Pair-Programming Semester Project            \n");
    serial_print("====================================================\n");

    // 2. Check Limine Base Revision
    if (!LIMINE_BASE_REVISION_SUPPORTED) {
        serial_print("[WARN] Base revision check: Limine version may be outdated.\n");
    } else {
        serial_print("[OK] Limine Boot Protocol v2 verified.\n");
    }

    // 3. Inspect Higher-Half Direct Map (HHDM)
    if (hhdm_req.response != NULL) {
        serial_print("[OK] HHDM offset: ");
        serial_print_hex(hhdm_req.response->offset);
        serial_print("\n");
    } else {
        serial_print("[WARN] HHDM response not provided by bootloader.\n");
    }

    // 4. Inspect Physical Memory Map
    if (memmap_req.response != NULL) {
        uint64_t usable_bytes = 0;
        uint64_t total_entries = memmap_req.response->entry_count;

        for (uint64_t i = 0; i < total_entries; i++) {
            struct limine_memmap_entry *entry = memmap_req.response->entries[i];
            if (entry->type == LIMINE_MEMMAP_USABLE) {
                usable_bytes += entry->length;
            }
        }

        serial_print("[OK] Memory map entries: ");
        serial_print_dec(total_entries);
        serial_print(", Usable RAM: ");
        serial_print_dec(usable_bytes / (1024 * 1024));
        serial_print(" MiB\n");
    }

    // 5. Initialize Framebuffer and Draw UI splash
    if (fb_req.response != NULL && fb_req.response->framebuffer_count > 0) {
        struct limine_framebuffer *fb = fb_req.response->framebuffers[0];
        fb_init(fb);

        serial_print("[OK] Framebuffer detected: ");
        serial_print_dec(fb->width);
        serial_print("x");
        serial_print_dec(fb->height);
        serial_print(" @ ");
        serial_print_dec(fb->bpp);
        serial_print("bpp\n");

        // Background: Deep Slate Navy
        fb_clear(FB_COLOR_NAVY);

        // Top Status Bar (Accent Blue)
        fb_fill_rect(0, 0, fb->width, 36, FB_COLOR_BLUE);

        // Header / Window card
        uint32_t card_w = 480;
        uint32_t card_h = 240;
        uint32_t card_x = (fb->width > card_w) ? (fb->width - card_w) / 2 : 10;
        uint32_t card_y = (fb->height > card_h) ? (fb->height - card_h) / 2 : 10;

        // Card Shadow & Body
        fb_fill_rect(card_x + 4, card_y + 4, card_w, card_h, 0x050811);
        fb_fill_rect(card_x, card_y, card_w, card_h, 0x1E293B);

        // Card Title Bar
        fb_fill_rect(card_x, card_y, card_w, 32, 0x334155);

        // Status Indicators (Red, Amber, Green dots)
        fb_fill_rect(card_x + 12, card_y + 11, 10, 10, FB_COLOR_RED);
        fb_fill_rect(card_x + 28, card_y + 11, 10, 10, FB_COLOR_AMBER);
        fb_fill_rect(card_x + 44, card_y + 11, 10, 10, FB_COLOR_GREEN);

        // Interior status widgets
        fb_fill_rect(card_x + 20, card_y + 50, card_w - 40, 24, FB_COLOR_CYAN);
        fb_fill_rect(card_x + 20, card_y + 86, card_w - 40, 24, FB_COLOR_GREEN);
        fb_fill_rect(card_x + 20, card_y + 122, card_w - 40, 24, FB_COLOR_PURPLE);

        // Bottom progress / ready bar
        fb_fill_rect(card_x + 20, card_y + 180, (card_w - 40) * 3 / 4, 16, FB_COLOR_AMBER);

        serial_print("[OK] UI Splash screen rendered on Framebuffer.\n");
    } else {
        serial_print("[WARN] No framebuffer available from Limine!\n");
    }

    serial_print("[SYS] Core initialized. Entering idle halt loop...\n\n");

    // Halt loop
    for (;;) {
        __asm__ volatile ("hlt");
    }
}
