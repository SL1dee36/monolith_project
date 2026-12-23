#ifndef MONOLITH_DRIVERS_TERMINAL_H
#define MONOLITH_DRIVERS_TERMINAL_H

#include <stdbool.h>

#include "drivers/framebuffer.h"

/**
 * @brief Инициализирует графический терминал.
 */
bool terminal_init(void);

/**
 * @brief Проверяет готовность терминала.
 */
bool terminal_is_initialized(void);

/**
 * @brief Очищает терминал.
 */
void terminal_clear(void);

/**
 * @brief Устанавливает цвета текста и фона.
 */
void terminal_set_colors(fb_color_t foreground, fb_color_t background);

/**
 * @brief Выводит один символ.
 */
void terminal_putc(char c);

/**
 * @brief Выводит строку.
 */
void terminal_write(const char *str);

#endif /* MONOLITH_DRIVERS_TERMINAL_H */
