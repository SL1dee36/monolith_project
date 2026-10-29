#include "drivers/framebuffer.h"
#include "drivers/font8x16.h"
#include "limine_reqs.h"

static uint32_t *framebuffer_virtual_address = NULL;
static uint32_t framebuffer_width = 0;
static uint32_t framebuffer_height = 0;
static uint32_t framebuffer_pitch_pixels = 0;
static bool framebuffer_ready = false;

bool framebuffer_initialize(void) {
    const struct limine_framebuffer *primary_framebuffer = limine_get_primary_framebuffer();
    if (primary_framebuffer == NULL || primary_framebuffer->address == NULL) {
        return false;
    }

    framebuffer_virtual_address = (uint32_t *)primary_framebuffer->address;
    framebuffer_width = (uint32_t)primary_framebuffer->width;
    framebuffer_height = (uint32_t)primary_framebuffer->height;
    framebuffer_pitch_pixels = (uint32_t)(primary_framebuffer->pitch / sizeof(uint32_t));
    framebuffer_ready = true;

    return true;
}

bool framebuffer_is_ready(void) {
    return framebuffer_ready;
}

struct screen_dimensions framebuffer_get_dimensions(void) {
    struct screen_dimensions dimensions;
    dimensions.width = framebuffer_width;
    dimensions.height = framebuffer_height;
    return dimensions;
}

void framebuffer_draw_pixel(struct pixel_coordinate position, uint32_t color) {
    if (!framebuffer_ready) {
        return;
    }
    if (position.x >= framebuffer_width || position.y >= framebuffer_height) {
        return;
    }
    uint32_t pixel_index = position.y * framebuffer_pitch_pixels + position.x;
    framebuffer_virtual_address[pixel_index] = color;
}

static void fill_scanline(uint32_t y_coordinate, uint32_t color) {
    uint32_t row_start_index = y_coordinate * framebuffer_pitch_pixels;
    for (uint32_t x_coordinate = 0; x_coordinate < framebuffer_width; x_coordinate++) {
        framebuffer_virtual_address[row_start_index + x_coordinate] = color;
    }
}

void framebuffer_clear(uint32_t clear_color) {
    if (!framebuffer_ready) {
        return;
    }
    for (uint32_t y_coordinate = 0; y_coordinate < framebuffer_height; y_coordinate++) {
        fill_scanline(y_coordinate, clear_color);
    }
}

static void draw_glyph_scanline(const struct glyph_render_target *target, uint32_t line_index) {
    uint8_t line_bits = target->glyph_bitmap[line_index];
    uint32_t current_y = target->top_left.y + line_index;
    if (current_y >= framebuffer_height) {
        return;
    }

    uint32_t row_start = current_y * framebuffer_pitch_pixels;
    for (uint32_t bit_index = 0; bit_index < FONT_GLYPH_WIDTH_PIXELS; bit_index++) {
        uint32_t current_x = target->top_left.x + bit_index;
        if (current_x >= framebuffer_width) {
            continue;
        }
        bool is_foreground = (line_bits & (0x80U >> bit_index)) != 0;
        uint32_t pixel_color = is_foreground ? target->foreground_color : target->background_color;
        framebuffer_virtual_address[row_start + current_x] = pixel_color;
    }
}

void framebuffer_draw_glyph(const struct glyph_render_target *target) {
    if (!framebuffer_ready || target == NULL || target->glyph_bitmap == NULL) {
        return;
    }
    for (uint32_t line_index = 0; line_index < FONT_GLYPH_HEIGHT_PIXELS; line_index++) {
        draw_glyph_scanline(target, line_index);
    }
}
