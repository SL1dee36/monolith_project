#ifndef MONOLITH_DRIVERS_KEYBOARD_H
#define MONOLITH_DRIVERS_KEYBOARD_H

#include <stdbool.h>
#include <stdint.h>

/* Размер кольцевого буфера (должен быть степенью двойки) */
#define KEYBOARD_BUFFER_SIZE 256

/* Интерфейс сервиса клавиатуры, доступный через локатор */
typedef struct {
    bool (*has_data)(void);
    int  (*getchar)(void);
} keyboard_service_t;

/* Имя сервиса в реестре локатора */
#define KEYBOARD_SERVICE_NAME "keyboard"

/* Специальные коды клавиш (>0xFF, чтобы не пересекаться с ASCII) */
enum {
    /* ASCII control codes */
    KEY_ESC = 0x1B,
    KEY_BACKSPACE = 0x08,
    KEY_TAB = 0x09,
    KEY_ENTER = 0x0A,

    /* Модификаторы */
    KEY_CTRL = 0x100,
    KEY_ALT = 0x101,
    KEY_SHIFT = 0x102,
    KEY_CAPS_LOCK = 0x103,

    /* Функциональные клавиши */
    KEY_F1 = 0x104,
    KEY_F2 = 0x105,
    KEY_F3 = 0x106,
    KEY_F4 = 0x107,
    KEY_F5 = 0x108,
    KEY_F6 = 0x109,
    KEY_F7 = 0x10A,
    KEY_F8 = 0x10B,
    KEY_F9 = 0x10C,
    KEY_F10 = 0x10D,
    KEY_F11 = 0x10E,
    KEY_F12 = 0x10F,

    /* Навигация */
    KEY_UP = 0x110,
    KEY_DOWN = 0x111,
    KEY_LEFT = 0x112,
    KEY_RIGHT = 0x113,
    KEY_HOME = 0x114,
    KEY_END = 0x115,
    KEY_PAGE_UP = 0x116,
    KEY_PAGE_DOWN = 0x117,
    KEY_INSERT = 0x118,
    KEY_DELETE = 0x119,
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