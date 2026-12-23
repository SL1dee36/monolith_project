/**
 * @file framebuffer.c
 * @brief Реализация драйвера графического фреймбуфера поверх ответа Limine.
 *
 * @details
 * Зачем нужен этот файл:
 *   Получает параметры экрана от `limine_framebuffer_request`, проверяет корректность
 *   формата пикселей (32-битный RGB, непересекающиеся сдвиги каналов, выравнивание адреса
 *   и шага строки `pitch` на 4 байта) и реализует прямую запись пикселей в видеопамять.
 *
 * Как это работает:
 *   - Координаты `(x, y)` переводятся в смещение в видеопамяти по формуле:
 *     `offset = y * pitch + x * 4`.
 *   - `fb_rgb()` упаковывает компоненты `(red, green, blue)` в 32-битное слово с учётом
 *     аппаратных сдвигов (`red_shift`, `green_shift`, `blue_shift`), которые зависят от
 *     конкретной видеокарты (RGB или BGR).
 *   - Поле `address` помечено `volatile uint8_t *`, чтобы компилятор не оптимизировал и не
 *     выбрасывал записи в видеопамять (MMIO).
 *
 * Словарь терминов для разработчика:
 *   - **Цветовые маски и сдвиги (`red_mask_shift`)**: видеокарты могут хранить каналы
 *     в порядке `0x00RRGGBB` или `0x00BBGGRR`; сдвиги позволяют формировать цвет универсально.
 *   - **`pitch` vs `width`**: всегда используйте `y * pitch` при вычислении адреса строки,
 *     иначе на реальном железе с ненулевым выравниванием строк картинка «поедет» по диагонали.
 */

#include "drivers/framebuffer.h"
#include "limine_reqs.h"

#include <stddef.h>

typedef struct {
    volatile uint8_t *address;

    uint64_t width;
    uint64_t height;
    uint64_t pitch;

    uint8_t red_shift;
    uint8_t green_shift;
    uint8_t blue_shift;

    bool initialized;
} framebuffer_state_t;

static framebuffer_state_t fb = {0};

bool fb_init(void) {
    struct limine_framebuffer_response *response = limine_framebuffer_request.response;

    if (response == NULL || response->framebuffer_count == 0 || response->framebuffers == NULL) {
        return false;
    }

    struct limine_framebuffer *info = response->framebuffers[0];

    if (info == NULL || info->address == NULL) {
        return false;
    }

    /*
     * MVP: поддерживаем только 32-битный RGB
     * с восьмибитными цветовыми каналами.
     */
    if (info->bpp != 32 || info->memory_model != LIMINE_FRAMEBUFFER_RGB ||
        info->red_mask_size != 8 || info->green_mask_size != 8 || info->blue_mask_size != 8) {
        return false;
    }

    if (info->red_mask_shift > 24 || info->green_mask_shift > 24 || info->blue_mask_shift > 24) {
        return false;
    }

    uint32_t red_mask = 0xFFu << info->red_mask_shift;

    uint32_t green_mask = 0xFFu << info->green_mask_shift;

    uint32_t blue_mask = 0xFFu << info->blue_mask_shift;

    if ((red_mask & green_mask) != 0 || (red_mask & blue_mask) != 0 ||
        (green_mask & blue_mask) != 0) {
        return false;
    }

    if (info->width == 0 || info->height == 0 || info->pitch == 0 ||
        info->width > UINT64_MAX / 4u || info->pitch < info->width * 4u ||
        info->height > UINT64_MAX / info->pitch) {
        return false;
    }

    /*
     * Проверяем выравнивание для безопасных
     * 32-битных обращений к пикселям.
     */
    if ((uintptr_t)info->address % 4u != 0 || info->pitch % 4u != 0) {
        return false;
    }

    fb.address = info->address;

    fb.width = info->width;
    fb.height = info->height;
    fb.pitch = info->pitch;

    fb.red_shift = info->red_mask_shift;
    fb.green_shift = info->green_mask_shift;
    fb.blue_shift = info->blue_mask_shift;

    fb.initialized = true;

    return true;
}

uint64_t fb_get_width(void) {
    return fb.width;
}

uint64_t fb_get_height(void) {
    return fb.height;
}

fb_color_t fb_rgb(uint8_t red, uint8_t green, uint8_t blue) {
    return ((uint32_t)red << fb.red_shift) | ((uint32_t)green << fb.green_shift) |
           ((uint32_t)blue << fb.blue_shift);
}

void fb_put_pixel(uint64_t x, uint64_t y, fb_color_t color) {
    if (!fb.initialized || x >= fb.width || y >= fb.height) {
        return;
    }

    uint64_t offset = y * fb.pitch + x * 4u;

    volatile uint32_t *pixel = (volatile uint32_t *)(fb.address + offset);

    *pixel = color;
}

void fb_fill_rect(uint64_t x, uint64_t y, uint64_t width, uint64_t height, fb_color_t color) {
    if (!fb.initialized || x >= fb.width || y >= fb.height) {
        return;
    }

    /*
     * Обрезаем прямоугольник по границам экрана.
     */
    if (width > fb.width - x) {
        width = fb.width - x;
    }

    if (height > fb.height - y) {
        height = fb.height - y;
    }

    for (uint64_t dy = 0; dy < height; dy++) {
        volatile uint32_t *row = (volatile uint32_t *)(fb.address + (y + dy) * fb.pitch + x * 4u);

        for (uint64_t dx = 0; dx < width; dx++) {
            row[dx] = color;
        }
    }
}

void fb_clear(fb_color_t color) {
    fb_fill_rect(0, 0, fb.width, fb.height, color);
}

void fb_scroll_up(uint64_t pixels, fb_color_t background) {
    if (!fb.initialized || pixels == 0) {
        return;
    }

    if (pixels >= fb.height) {
        fb_clear(background);
        return;
    }

    uint64_t remaining = fb.height - pixels;

    for (uint64_t y = 0; y < remaining; y++) {
        volatile uint32_t *destination = (volatile uint32_t *)(fb.address + y * fb.pitch);

        volatile const uint32_t *source =
            (volatile const uint32_t *)(fb.address + (y + pixels) * fb.pitch);

        for (uint64_t x = 0; x < fb.width; x++) {
            destination[x] = source[x];
        }
    }

    fb_fill_rect(0, remaining, fb.width, pixels, background);
}
