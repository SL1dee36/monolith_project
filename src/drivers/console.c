#include "drivers/console.h"
#include "drivers/framebuffer.h"
#include "drivers/font8x16.h"
#include "kernel/sync.h"
#include "lib/string.h"

static struct console_cell console_grid[CONSOLE_MAX_ROWS][CONSOLE_MAX_COLUMNS];
static uint32_t console_columns_count = 80;
static uint32_t console_rows_count = 25;
static uint32_t cursor_column = 0;
static uint32_t cursor_row = 0;
static struct console_color_pair current_colors = {
    .foreground = CONSOLE_COLOR_FOREGROUND,
    .background = CONSOLE_COLOR_BACKGROUND
};
static bool console_initialized = false;
static spinlock_t console_lock = SPINLOCK_INITIALIZER;

static void render_cell_at(uint32_t row_index, uint32_t column_index) {
    struct console_cell cell = console_grid[row_index][column_index];
    struct glyph_render_target render_target;
    render_target.top_left.x = column_index * FONT_GLYPH_WIDTH_PIXELS;
    render_target.top_left.y = row_index * FONT_GLYPH_HEIGHT_PIXELS;
    render_target.glyph_bitmap = font_get_glyph_bitmap(cell.character);
    render_target.foreground_color = cell.foreground_color;
    render_target.background_color = cell.background_color;
    framebuffer_draw_glyph(&render_target);
}

static void clear_single_cell(uint32_t row_index, uint32_t column_index) {
    console_grid[row_index][column_index].character = ' ';
    console_grid[row_index][column_index].foreground_color = current_colors.foreground;
    console_grid[row_index][column_index].background_color = current_colors.background;
}

static void clear_grid_row(uint32_t row_index) {
    for (uint32_t column_index = 0; column_index < console_columns_count; column_index++) {
        clear_single_cell(row_index, column_index);
    }
}

static void redraw_full_screen(void) {
    for (uint32_t row_index = 0; row_index < console_rows_count; row_index++) {
        for (uint32_t column_index = 0; column_index < console_columns_count; column_index++) {
            render_cell_at(row_index, column_index);
        }
    }
}

static void shift_grid_rows_up(void) {
    for (uint32_t row_index = 0; row_index + 1 < console_rows_count; row_index++) {
        for (uint32_t column_index = 0; column_index < console_columns_count; column_index++) {
            console_grid[row_index][column_index] = console_grid[row_index + 1][column_index];
        }
    }
    clear_grid_row(console_rows_count - 1);
}

void console_scroll_up(void) {
    shift_grid_rows_up();
    redraw_full_screen();
}

static void advance_to_newline(void) {
    cursor_column = 0;
    cursor_row++;
    if (cursor_row >= console_rows_count) {
        console_scroll_up();
        cursor_row = console_rows_count - 1;
    }
}

static void handle_backspace(void) {
    if (cursor_column > 0) {
        cursor_column--;
        clear_single_cell(cursor_row, cursor_column);
        render_cell_at(cursor_row, cursor_column);
    }
}

static void handle_tab(void) {
    cursor_column = (cursor_column + 4) & ~3U;
    if (cursor_column >= console_columns_count) {
        advance_to_newline();
    }
}

static void write_printable_character(char character_code) {
    console_grid[cursor_row][cursor_column].character = character_code;
    console_grid[cursor_row][cursor_column].foreground_color = current_colors.foreground;
    console_grid[cursor_row][cursor_column].background_color = current_colors.background;
    render_cell_at(cursor_row, cursor_column);

    cursor_column++;
    if (cursor_column >= console_columns_count) {
        advance_to_newline();
    }
}

void console_write_char(char character_code) {
    if (!console_initialized) {
        return;
    }
    spinlock_acquire(&console_lock);
    if (character_code == '\n') {
        advance_to_newline();
    } else if (character_code == '\r') {
        cursor_column = 0;
    } else if (character_code == '\b') {
        handle_backspace();
    } else if (character_code == '\t') {
        handle_tab();
    } else {
        write_printable_character(character_code);
    }
    spinlock_release(&console_lock);
}

void console_write_string(const char *null_terminated_string) {
    if (null_terminated_string == NULL) {
        return;
    }
    while (*null_terminated_string != '\0') {
        console_write_char(*null_terminated_string);
        null_terminated_string++;
    }
}

void console_clear_screen(void) {
    spinlock_acquire(&console_lock);
    for (uint32_t row_index = 0; row_index < console_rows_count; row_index++) {
        clear_grid_row(row_index);
    }
    framebuffer_clear(current_colors.background);
    cursor_column = 0;
    cursor_row = 0;
    spinlock_release(&console_lock);
}

void console_initialize(void) {
    struct screen_dimensions dimensions = framebuffer_get_dimensions();
    uint32_t calculated_columns = dimensions.width / FONT_GLYPH_WIDTH_PIXELS;
    uint32_t calculated_rows = dimensions.height / FONT_GLYPH_HEIGHT_PIXELS;

    console_columns_count = (calculated_columns > CONSOLE_MAX_COLUMNS) ? CONSOLE_MAX_COLUMNS : calculated_columns;
    console_rows_count = (calculated_rows > CONSOLE_MAX_ROWS) ? CONSOLE_MAX_ROWS : calculated_rows;
    if (console_columns_count == 0) console_columns_count = 80;
    if (console_rows_count == 0) console_rows_count = 25;

    console_initialized = true;
    console_clear_screen();
}

bool console_is_initialized(void) {
    return console_initialized;
}

void console_set_colors(struct console_color_pair colors) {
    spinlock_acquire(&console_lock);
    current_colors = colors;
    spinlock_release(&console_lock);
}

struct console_color_pair console_get_colors(void) {
    return current_colors;
}
