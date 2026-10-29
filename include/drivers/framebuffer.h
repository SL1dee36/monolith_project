#ifndef MONOLITH_DRIVERS_FRAMEBUFFER_H
#define MONOLITH_DRIVERS_FRAMEBUFFER_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

struct pixel_coordinate {
    uint32_t x;
    uint32_t y;
};

struct screen_dimensions {
    uint32_t width;
    uint32_t height;
};

struct glyph_render_target {
    struct pixel_coordinate top_left;
    const uint8_t *glyph_bitmap;
    uint32_t foreground_color;
    uint32_t background_color;
};

bool framebuffer_initialize(void);
bool framebuffer_is_ready(void);
struct screen_dimensions framebuffer_get_dimensions(void);
void framebuffer_draw_pixel(struct pixel_coordinate position, uint32_t color);
void framebuffer_clear(uint32_t clear_color);
void framebuffer_draw_glyph(const struct glyph_render_target *target);

#endif /* MONOLITH_DRIVERS_FRAMEBUFFER_H */
