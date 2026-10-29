#ifndef MONOLITH_DRIVERS_CONSOLE_H
#define MONOLITH_DRIVERS_CONSOLE_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#define CONSOLE_COLOR_BACKGROUND  0x000F172AU  /* Midnight Slate */
#define CONSOLE_COLOR_FOREGROUND  0x00F8FAFCU  /* Soft White */
#define CONSOLE_COLOR_EMERALD     0x0010B981U  /* [OK] Emerald */
#define CONSOLE_COLOR_SKY         0x0038BDF8U  /* [INIT] Sky */
#define CONSOLE_COLOR_AMBER       0x00F59E0BU  /* [WARN] Amber */
#define CONSOLE_COLOR_ROSE        0x00EF4444U  /* [PANIC] Crimson */
#define CONSOLE_COLOR_GOLD        0x00FBBF24U  /* Prompt Gold */
#define CONSOLE_COLOR_MUTED       0x0064748BU  /* Muted Slate Gray */

#define CONSOLE_MAX_COLUMNS 160
#define CONSOLE_MAX_ROWS 60

struct console_cell {
    char character;
    uint32_t foreground_color;
    uint32_t background_color;
};

struct console_color_pair {
    uint32_t foreground;
    uint32_t background;
};

void console_initialize(void);
bool console_is_initialized(void);
void console_set_colors(struct console_color_pair colors);
struct console_color_pair console_get_colors(void);
void console_write_char(char character_code);
void console_write_string(const char *null_terminated_string);
void console_clear_screen(void);
void console_scroll_up(void);

#endif /* MONOLITH_DRIVERS_CONSOLE_H */
