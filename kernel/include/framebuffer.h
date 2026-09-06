#ifndef _DRIVERS_FRAMEBUFFER_H
#define _DRIVERS_FRAMEBUFFER_H 1

#include <stdint.h>
#include "limine.h"

/**
 * Colors in 0x00RRGGBB format
 */
#define FB_COLOR_BLACK       0x000000
#define FB_COLOR_WHITE       0xFFFFFF
#define FB_COLOR_RED         0xEF4444
#define FB_COLOR_GREEN       0x22C55E
#define FB_COLOR_BLUE        0x3B82F6
#define FB_COLOR_NAVY        0x0F172A
#define FB_COLOR_CYAN        0x06B6D4
#define FB_COLOR_AMBER       0xF59E0B
#define FB_COLOR_PURPLE      0x8B5CF6

/**
 * Initialize framebuffer driver with Limine framebuffer data
 */
void fb_init(struct limine_framebuffer *fb);

/**
 * Put a single pixel on the screen
 */
void fb_put_pixel(uint32_t x, uint32_t y, uint32_t color);

/**
 * Clear the whole screen with a single color
 */
void fb_clear(uint32_t color);

/**
 * Draw a filled rectangle
 */
void fb_fill_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t color);

/**
 * Get screen dimensions
 */
uint32_t fb_get_width(void);
uint32_t fb_get_height(void);

#endif
