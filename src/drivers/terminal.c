#include "drivers/terminal.h"
#include "fonts/font8x8_basic.h"

#include <stddef.h>
#include <stdint.h>

#define FONT_WIDTH 8u
#define FONT_HEIGHT 8u

#define FONT_SCALE 2u

#define CELL_WIDTH (FONT_WIDTH * FONT_SCALE)
#define CELL_HEIGHT (FONT_HEIGHT * FONT_SCALE)

#define TAB_SIZE 4u

typedef struct {
    uint64_t columns;
    uint64_t rows;

    uint64_t cursor_x;
    uint64_t cursor_y;

    fb_color_t foreground;
    fb_color_t background;

    bool initialized;
} terminal_state_t;

static terminal_state_t terminal = {0};

static void terminal_draw_glyph(unsigned char c, uint64_t column, uint64_t row) {
    if (c >= 128) {
        c = '?';
    }

    uint64_t pixel_x = column * CELL_WIDTH;
    uint64_t pixel_y = row * CELL_HEIGHT;

    const unsigned char *glyph = font8x8_basic[c];

    for (uint64_t y = 0; y < FONT_HEIGHT; y++) {
        for (uint64_t x = 0; x < FONT_WIDTH; x++) {

            bool bit = (glyph[y] & (1u << x)) != 0;

            fb_color_t color = bit ? terminal.foreground : terminal.background;

            fb_fill_rect(pixel_x + x * FONT_SCALE, pixel_y + y * FONT_SCALE, FONT_SCALE, FONT_SCALE,
                         color);
        }
    }
}

static void terminal_scroll_if_needed(void) {
    if (terminal.cursor_y < terminal.rows) {
        return;
    }

    fb_scroll_up(CELL_HEIGHT, terminal.background);

    terminal.cursor_y = terminal.rows - 1;
}

static void terminal_newline(void) {
    terminal.cursor_x = 0;
    terminal.cursor_y++;

    terminal_scroll_if_needed();
}

static void terminal_put_printable(unsigned char c) {
    terminal_draw_glyph(c, terminal.cursor_x, terminal.cursor_y);

    terminal.cursor_x++;

    if (terminal.cursor_x >= terminal.columns) {
        terminal_newline();
    }
}

static void terminal_backspace(void) {
    if (terminal.cursor_x > 0) {
        terminal.cursor_x--;
    } else if (terminal.cursor_y > 0) {
        terminal.cursor_y--;
        terminal.cursor_x = terminal.columns - 1;
    } else {
        return;
    }

    terminal_draw_glyph(' ', terminal.cursor_x, terminal.cursor_y);
}

static void terminal_tab(void) {
    uint64_t spaces = TAB_SIZE - terminal.cursor_x % TAB_SIZE;

    while (spaces != 0) {
        terminal_put_printable(' ');
        spaces--;
    }
}

bool terminal_init(void) {
    terminal.initialized = false;

    terminal.columns = fb_get_width() / CELL_WIDTH;

    /*
     * Количество полных текстовых строк.
     */
    terminal.rows = fb_get_height() / CELL_HEIGHT;

    if (terminal.columns == 0 || terminal.rows == 0) {
        return false;
    }

    terminal.foreground = fb_rgb(230, 230, 230);

    terminal.background = fb_rgb(15, 20, 30);

    terminal.initialized = true;

    terminal_clear();

    return true;
}

bool terminal_is_initialized(void) {
    return terminal.initialized;
}

void terminal_clear(void) {
    if (!terminal.initialized) {
        return;
    }

    terminal.cursor_x = 0;
    terminal.cursor_y = 0;

    fb_clear(terminal.background);
}

void terminal_set_colors(fb_color_t foreground, fb_color_t background) {
    terminal.foreground = foreground;
    terminal.background = background;
}

void terminal_putc(char c) {
    if (!terminal.initialized) {
        return;
    }

    switch (c) {
        case '\n':
            terminal_newline();
            break;

        case '\r':
            terminal.cursor_x = 0;
            break;

        case '\t':
            terminal_tab();
            break;

        case '\b':
            terminal_backspace();
            break;

        default:
            if ((unsigned char)c >= 32) {
                terminal_put_printable((unsigned char)c);
            }
            break;
    }
}

void terminal_write(const char *str) {
    if (str == NULL) {
        return;
    }

    while (*str != '\0') {
        terminal_putc(*str++);
    }
}
