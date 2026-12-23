#include "drivers/fb.h"
#include "limine_reqs.h"

/* Сохранённая геометрия и маски RGB */
static volatile uint32_t *g_fb_ptr = NULL;
static uint64_t g_width, g_height, g_stride; /* stride — в пикселях */
static uint8_t g_r_shift, g_g_shift, g_b_shift;
static uint8_t g_r_size,  g_g_size,  g_b_size;

/* Масштабирование 8-битного канала в поле маски */
static uint32_t fb_channel(uint8_t val, uint8_t mask_size, uint8_t shift) {
    if (mask_size == 0) {
        return 0;
    }
    uint64_t max = ((uint64_t)1 << mask_size) - 1;
    return (uint32_t)(((uint64_t)val * max / 255) << shift);
}

/* Упаковка RGB888 (0xRRGGBB) в формат фреймбуфера согласно маскам */
static uint32_t fb_pack_rgb(uint32_t rgb) {
    uint8_t r = (uint8_t)((rgb >> 16) & 0xFF);
    uint8_t g = (uint8_t)((rgb >> 8)  & 0xFF);
    uint8_t b = (uint8_t)( rgb        & 0xFF);
    return fb_channel(r, g_r_size, g_r_shift)
         | fb_channel(g, g_g_size, g_g_shift)
         | fb_channel(b, g_b_size, g_b_shift);
}

void fb_init(void) {
    if (framebuffer_request.response == NULL) {
        return;
    }
    if (framebuffer_request.response->framebuffer_count < 1) {
        return;
    }

    struct limine_framebuffer *fb =
        framebuffer_request.response->framebuffers[0];

    /* Драйвер поддерживает только 32-битный RGB-фреймбуфер */
    if (fb->memory_model != LIMINE_FRAMEBUFFER_RGB || fb->bpp != 32) {
        return;
    }

    g_fb_ptr  = (volatile uint32_t *)fb->address;
    g_width   = fb->width;
    g_height  = fb->height;
    g_stride  = fb->pitch / 4; /* pitch в байтах → в пикселях (32 bpp) */

    g_r_shift = fb->red_mask_shift;
    g_g_shift = fb->green_mask_shift;
    g_b_shift = fb->blue_mask_shift;
    g_r_size  = fb->red_mask_size;
    g_g_size  = fb->green_mask_size;
    g_b_size  = fb->blue_mask_size;
}

int fb_ready(void) {
    return g_fb_ptr != NULL;
}

void fb_put_pixel(uint64_t x, uint64_t y, uint32_t rgb) {
    if (g_fb_ptr == NULL) {
        return;
    }
    if (x >= g_width || y >= g_height) {
        return; /* проверка границ */
    }
    g_fb_ptr[y * g_stride + x] = fb_pack_rgb(rgb);
}

void fb_fill_rect(uint64_t x, uint64_t y, uint64_t w, uint64_t h, uint32_t rgb) {
    if (g_fb_ptr == NULL) {
        return;
    }
    if (x >= g_width || y >= g_height) {
        return; /* прямоугольник полностью вне экрана */
    }
    if (w == 0 || h == 0) {
        return;
    }

    /* Обрезаем прямоугольник по границам видеобуфера */
    if (w > g_width  - x) w = g_width  - x;
    if (h > g_height - y) h = g_height - y;

    uint32_t pixel = fb_pack_rgb(rgb);
    for (uint64_t row = 0; row < h; row++) {
        uint64_t base = (y + row) * g_stride + x;
        for (uint64_t col = 0; col < w; col++) {
            g_fb_ptr[base + col] = pixel;
        }
    }
}

void fb_clear(uint32_t rgb) {
    fb_fill_rect(0, 0, g_width, g_height, rgb);
}