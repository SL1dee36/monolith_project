#include "framebuffer.h"

static struct limine_framebuffer *g_fb = 0;

void fb_init(struct limine_framebuffer *fb) {
    g_fb = fb;
}

uint32_t fb_get_width(void) {
    return g_fb ? (uint32_t)g_fb->width : 0;
}

uint32_t fb_get_height(void) {
    return g_fb ? (uint32_t)g_fb->height : 0;
}

void fb_put_pixel(uint32_t x, uint32_t y, uint32_t color) {
    if (!g_fb || x >= g_fb->width || y >= g_fb->height) {
        return;
    }

    if (g_fb->bpp == 32) {
        uint32_t *pixel_addr = (uint32_t *)((uint8_t *)g_fb->address + y * g_fb->pitch + x * 4);
        *pixel_addr = color;
    }
}

void fb_clear(uint32_t color) {
    if (!g_fb) return;
    for (uint32_t y = 0; y < g_fb->height; y++) {
        for (uint32_t x = 0; x < g_fb->width; x++) {
            fb_put_pixel(x, y, color);
        }
    }
}

void fb_fill_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t color) {
    if (!g_fb) return;
    for (uint32_t row = 0; row < h; row++) {
        for (uint32_t col = 0; col < w; col++) {
            fb_put_pixel(x + col, y + row, color);
        }
    }
}
