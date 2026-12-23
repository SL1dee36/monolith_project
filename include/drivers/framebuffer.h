/**
 * @file framebuffer.h
 * @brief Интерфейс драйвера графического фреймбуфера (Framebuffer).
 *
 * @details
 * Зачем нужен этот файл:
 *   В современных UEFI/Limine-системах устаревший текстовый режим VGA (`0xB8000`) часто
 *   недоступен. Вместо него загрузчик переводит видеокарту в линейный графический режим
 *   и выдаёт ядру **Framebuffer** — область видеопамяти, где каждая точка экрана (пиксель)
 *   представлена 32-битным числом цвета (`fb_color_t`). Драйвер фреймбуфера предоставляет
 *   базовые графические примитивы: рисование пикселя, заливку прямоугольника, очистку
 *   экрана и вертикальную прокрутку изображения.
 *
 * Словарь терминов для разработчика:
 *   - **Framebuffer (Кадровый буфер)**: массив пикселей в видеопамяти, содержимое которого
 *     видеокарта непрерывно выводит на монитор.
 *   - **Pitch (Шаг строки)**: реальное количество байт в одной горизонтальной строке
 *     видеопамяти; может быть больше `width * 4` из-за аппаратного выравнивания видеокарты.
 *   - **BPP (Bits Per Pixel)**: глубина цвета (в данном драйвере поддерживается 32 бита на
 *     пиксель с 8-битными каналами R, G, B).
 */

#ifndef MONOLITH_DRIVERS_FRAMEBUFFER_H
#define MONOLITH_DRIVERS_FRAMEBUFFER_H

#include <stdbool.h>
#include <stdint.h>

typedef uint32_t fb_color_t;

/**
 * @brief Инициализирует framebuffer.
 */
bool fb_init(void);

/**
 * @brief Возвращает ширину экрана в пикселях.
 */
uint64_t fb_get_width(void);

/**
 * @brief Возвращает высоту экрана в пикселях.
 */
uint64_t fb_get_height(void);

/**
 * @brief Формирует цвет с учётом формата framebuffer.
 */
fb_color_t fb_rgb(uint8_t red, uint8_t green, uint8_t blue);

/**
 * @brief Рисует один пиксель.
 */
void fb_put_pixel(uint64_t x, uint64_t y, fb_color_t color);

/**
 * @brief Рисует заполненный прямоугольник.
 */
void fb_fill_rect(uint64_t x, uint64_t y, uint64_t width, uint64_t height, fb_color_t color);

/**
 * @brief Заполняет весь экран заданным цветом.
 */
void fb_clear(fb_color_t color);

/**
 * @brief Сдвигает изображение вверх.
 *
 * @param pixels Количество пиксельных строк.
 * @param background Цвет освобождённой области.
 */
void fb_scroll_up(uint64_t pixels, fb_color_t background);

#endif /* MONOLITH_DRIVERS_FRAMEBUFFER_H */
