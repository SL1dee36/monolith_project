/**
 * @file terminal.h
 * @brief Интерфейс графического текстового терминала поверх фреймбуфера.
 *
 * @details
 * Зачем нужен этот файл:
 *   Фреймбуфер умеет рисовать только пиксели и прямоугольники. Чтобы `kprintf()` мог
 *   печатать на экран читаемый текст, нужен слой эмуляции текстового терминала: он
 *   делит экран на сетку знакомест, хранит координаты курсора `(cursor_x, cursor_y)`,
 *   отрисовывает символы растровым шрифтом и автоматически прокручивает экран вверх при
 *   достижении нижней границы.
 *
 * Словарь терминов для разработчика:
 *   - **Глиф (Glyph)**: графическое изображение одного символа (в данном терминале —
 *     битовая матрица `8x8` пикселей, масштабированная в `FONT_SCALE = 2` раза до `16x16`).
 *   - **Знакоместо (Cell)**: прямоугольная ячейка экрана фиксированного размера, в которой
 *     отображается один символ моноширинного шрифта.
 */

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
