#ifndef MONOLITH_DRIVERS_FB_H
#define MONOLITH_DRIVERS_FB_H

#include <stdint.h>
#include <stddef.h>

/* Инициализация драйвера: читает ответ Limine, сохраняет геометрию и маски RGB.
 * Безопасно вызывать до готовности — при отсутствии фреймбуфера fb_ready() вернёт 0. */
void fb_init(void);

/* Готовность драйвера (1 — можно рисовать, 0 — нет). */
int fb_ready(void);

/* Примитивы. Все координаты и размеры — в пикселях.
 * Выход за пределы видеобуфера отсекается внутри функций. */
void fb_put_pixel(uint64_t x, uint64_t y, uint32_t rgb);
void fb_fill_rect(uint64_t x, uint64_t y, uint64_t w, uint64_t h, uint32_t rgb);
void fb_clear(uint32_t rgb);

#endif /* MONOLITH_DRIVERS_FB_H */