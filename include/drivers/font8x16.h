#ifndef MONOLITH_DRIVERS_FONT8X16_H
#define MONOLITH_DRIVERS_FONT8X16_H

#include <stdint.h>
#include <stddef.h>

#define FONT_GLYPH_WIDTH_PIXELS 8
#define FONT_GLYPH_HEIGHT_PIXELS 16
#define FONT_FIRST_ASCII_CHARACTER 32
#define FONT_LAST_ASCII_CHARACTER 126

const uint8_t *font_get_glyph_bitmap(char ascii_character);

#endif /* MONOLITH_DRIVERS_FONT8X16_H */
