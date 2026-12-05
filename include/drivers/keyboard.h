#ifndef MONOLITH_DRIVERS_KEYBOARD_H
#define MONOLITH_DRIVERS_KEYBOARD_H

#include <stdint.h>
#include <stdbool.h>

/* Размер кольцевого буфера (должен быть степенью двойки для удобства) */
#define KEYBOARD_BUFFER_SIZE 256

/* Специальные коды клавиш (значения > 0xFF, чтобы не пересекаться с ASCII) */
enum {
    KEY_ESC        = 0x1B,   /* ASCII ESC */
    KEY_BACKSPACE  = 0x08,   /* ASCII BS  */
    KEY_TAB        = 0x09,   /* ASCII TAB */
    KEY_ENTER      = 0x0A,   /* ASCII LF  */

    KEY_CTRL       = 0x100,
    KEY_ALT        = 0x101,
    KEY_SHIFT      = 0x102,
    KEY_CAPS_LOCK  = 0x103,

    KEY_F1         = 0x104,
    KEY_F2         = 0x105,
    KEY_F3         = 0x106,
    KEY_F4         = 0x107,
    KEY_F5         = 0x108,
    KEY_F6         = 0x109,
    KEY_F7         = 0x10A,
    KEY_F8         = 0x10B,
    KEY_F9         = 0x10C,
    KEY_F10        = 0x10D,
    KEY_F11        = 0x10E,
    KEY_F12        = 0x10F,

    KEY_UP         = 0x110,
    KEY_DOWN       = 0x111,
    KEY_LEFT       = 0x112,
    KEY_RIGHT      = 0x113,
    KEY_HOME       = 0x114,
    KEY_END        = 0x115,
    KEY_PAGE_UP    = 0x116,
    KEY_PAGE_DOWN  = 0x117,
    KEY_INSERT     = 0x118,
    KEY_DELETE     = 0x119,
};

/**
 * @brief Инициализация драйвера клавиатуры.
 *
 * Сбрасывает состояние, очищает кольцевой буфер,
 * регистрирует обработчик IRQ1 и разрешает линию IRQ1.
 */
void keyboard_init(void);

/**
 * @brief Проверяет, есть ли данные в кольцевом буфере.
 * @return true, если буфер не пуст.
 */
bool keyboard_has_data(void);

/**
 * @brief Извлекает один символ из буфера.
 *
 * @return Следующий символ (0..255 — ASCII, >255 — специальный код)
 *         или -1, если буфер пуст.
 */
int keyboard_getchar(void);

#endif /* MONOLITH_DRIVERS_KEYBOARD_H */