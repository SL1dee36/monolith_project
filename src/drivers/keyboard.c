/**
 * @file keyboard.c
 * @brief Реализация драйвера клавиатуры PS/2 (Scan Code Set 1, модификаторы, IRQ1).
 *
 * @details
 * Зачем нужен этот файл:
 *   Обрабатывает прерывания от клавиатуры (`IRQ1`), считывает аппаратные скан-коды из
 *   порта `0x60`, отслеживает состояние клавиш-модификаторов (`Shift`, `Ctrl`, `Alt`,
 *   `Caps Lock`), преобразует нажатия в ASCII-символы по таблице US-раскладки и
 *   помещает их в кольцевой буфер.
 *
 * Как это работает:
 *   - **Скан-коды (Scan Code Set 1)**: клавиатура присылает не ASCII-букву, а физический
 *     номер клавиши (make-код при нажатии, и `make_code | 0x80` — break-код при отпускании).
 *   - **Префикс `0xE0`**: расширенные клавиши (стрелки, `Home`, `End`, `Delete`, правый
 *     `Ctrl`/`Alt`) присылают сначала байт `0xE0`, а следующим прерыванием — сам код.
 *   - Переменные, разделяемые между обработчиком IRQ1 и `keyboard_getchar()`, помечены
 *     `volatile`, а чтение из буфера защищено кратковременным отключением прерываний (`cli`).
 *   - В конце обработчика обязательно вызывается `irq_eoi(1)` для продолжения приёма нажатий.
 *
 * Словарь терминов для разработчика:
 *   - **Скан-код (Scancode)**: аппаратный код клавиши на клавиатуре.
 *   - **Make / Break code**: код нажатия (бит 7 = `0`) и код отпускания (бит 7 = `1`).
 */

#include "drivers/keyboard.h"
#include "idt/idt.h"
#include "idt/irq.h"
#include "arch/io.h"

/* ---------- кольцевой буфер ---------- */
static volatile uint8_t buffer[KEYBOARD_BUFFER_SIZE];
static volatile uint32_t head;  /* индекс для записи */
static volatile uint32_t tail;  /* индекс для чтения */
static volatile uint32_t count; /* количество элементов */

/* ---------- состояние модификаторов ---------- */
static volatile bool left_shift_pressed;
static volatile bool right_shift_pressed;
static volatile bool caps_lock;
static volatile bool ctrl_pressed;
static volatile bool alt_pressed;

/* Флаг расширенного скан-кода (префикс 0xE0) */
static volatile bool extended_scancode;

/* ---------- таблицы US-раскладки (scan code set 1) ---------- */
/* Значения — байты в hex, чтобы избежать проблем с escape-последовательностями
   при копировании/сравнении. Соответствие: 0x08=\b, 0x09=\t, 0x0A=\n,
   0x27=', 0x5C=\\ */
// clang-format off
static const char keymap_normal[128] = {
    [0x02] = '1',
    [0x03] = '2',
    [0x04] = '3',
    [0x05] = '4',
    [0x06] = '5',
    [0x07] = '6',
    [0x08] = '7',
    [0x09] = '8',
    [0x0A] = '9',
    [0x0B] = '0',
    [0x0C] = '-',
    [0x0D] = '=',
    [0x0E] = 0x08, /* backspace */
    [0x0F] = 0x09, /* tab */
    [0x10] = 'q',
    [0x11] = 'w',
    [0x12] = 'e',
    [0x13] = 'r',
    [0x14] = 't',
    [0x15] = 'y',
    [0x16] = 'u',
    [0x17] = 'i',
    [0x18] = 'o',
    [0x19] = 'p',
    [0x1A] = '[',
    [0x1B] = ']',
    [0x1C] = 0x0A, /* newline */
    [0x1E] = 'a',
    [0x1F] = 's',
    [0x20] = 'd',
    [0x21] = 'f',
    [0x22] = 'g',
    [0x23] = 'h',
    [0x24] = 'j',
    [0x25] = 'k',
    [0x26] = 'l',
    [0x27] = ';',
    [0x28] = 0x27, /* single quote */
    [0x29] = '`',
    [0x2B] = 0x5C, /* backslash */
    [0x2C] = 'z',
    [0x2D] = 'x',
    [0x2E] = 'c',
    [0x2F] = 'v',
    [0x30] = 'b',
    [0x31] = 'n',
    [0x32] = 'm',
    [0x33] = ',',
    [0x34] = '.',
    [0x35] = '/',
    [0x39] = ' ',
};

static const char keymap_shift[128] = {
    [0x02] = '!',
    [0x03] = '@',
    [0x04] = '#',
    [0x05] = '$',
    [0x06] = '%',
    [0x07] = '^',
    [0x08] = '&',
    [0x09] = '*',
    [0x0A] = '(',
    [0x0B] = ')',
    [0x0C] = '_',
    [0x0D] = '+',
    [0x0E] = 0x08, /* backspace */
    [0x0F] = 0x09, /* tab */
    [0x10] = 'Q',
    [0x11] = 'W',
    [0x12] = 'E',
    [0x13] = 'R',
    [0x14] = 'T',
    [0x15] = 'Y',
    [0x16] = 'U',
    [0x17] = 'I',
    [0x18] = 'O',
    [0x19] = 'P',
    [0x1A] = '{',
    [0x1B] = '}',
    [0x1C] = 0x0A, /* newline */
    [0x1E] = 'A',
    [0x1F] = 'S',
    [0x20] = 'D',
    [0x21] = 'F',
    [0x22] = 'G',
    [0x23] = 'H',
    [0x24] = 'J',
    [0x25] = 'K',
    [0x26] = 'L',
    [0x27] = ':',
    [0x28] = '"',
    [0x29] = '~',
    [0x2B] = '|',
    [0x2C] = 'Z',
    [0x2D] = 'X',
    [0x2E] = 'C',
    [0x2F] = 'V',
    [0x30] = 'B',
    [0x31] = 'N',
    [0x32] = 'M',
    [0x33] = '<',
    [0x34] = '>',
    [0x35] = '?',
    [0x39] = ' ',
};
// clang-format on

/* ---------- кольцевой буфер: запись ---------- */
static void keyboard_push(uint8_t scancode) {
    /* обновляем состояние модификаторов и преобразуем в символ */
    bool make = (scancode & 0x80) == 0;
    uint8_t code = scancode & 0x7F;

    /* расширенные коды (0xE0) */
    if (extended_scancode) {
        extended_scancode = false;
        /* здесь можно обрабатывать расширенные коды (стрелки и т.п.) */
        if (!make) {
            return;
        }
        /* TODO: добавить обработку специальных клавиш, если нужно */
        return;
    }

    /* префикс расширенного кода */
    if (scancode == 0xE0) {
        extended_scancode = true;
        return;
    }

    /* модификаторы: обрабатываем и make, и break */
    switch (code) {
        case 0x2A: /* Left Shift */
            left_shift_pressed = make;
            return;
        case 0x36: /* Right Shift */
            right_shift_pressed = make;
            return;
        case 0x1D: /* Ctrl */
            ctrl_pressed = make;
            return;
        case 0x38: /* Alt */
            alt_pressed = make;
            return;
        case 0x3A: /* Caps Lock */
            if (make) {
                caps_lock = !caps_lock;
            }
            return;
    }

    /* остальные клавиши обрабатываем только по make-коду */
    if (!make) {
        return;
    }

    /* получаем ASCII-символ с учётом Shift и Caps Lock */
    bool shift_pressed = left_shift_pressed || right_shift_pressed;
    char ch = 0;
    if (code < 128) {
        bool is_letter = (code >= 0x10 && code <= 0x19) || /* q..p */
                         (code >= 0x1E && code <= 0x26) || /* a..l */
                         (code >= 0x2C && code <= 0x32);   /* z..m */

        bool use_shift = shift_pressed;
        if (is_letter) {
            use_shift = shift_pressed ^ caps_lock;
        }

        ch = use_shift ? keymap_shift[code] : keymap_normal[code];
    }

    /* если символ не определён, выходим */
    if (ch == 0) {
        return;
    }

    /* записываем в буфер, если есть место */
    if (count < KEYBOARD_BUFFER_SIZE) {
        buffer[head] = (uint8_t)ch;
        head = (head + 1) & (KEYBOARD_BUFFER_SIZE - 1);
        count++;
    }
    /* при переполнении символ отбрасывается, но состояние модификаторов
       уже обновлено, поэтому «потери состояния» не происходит */
}

/* ---------- IRQ1 handler ---------- */
static void keyboard_irq_handler(interrupt_frame_t *frame) {
    (void)frame; /* не используется */

    /* читаем один байт из порта данных PS/2 */
    uint8_t scancode = inb(0x60);

    /* передаём в буфер и обработку состояния */
    keyboard_push(scancode);

    serial_print("IRQ1\n");

    (void)irq_eoi(1);
}

/* ---------- публичные функции ---------- */
void keyboard_init(void) {
    /* сброс состояния */
    head = tail = count = 0;
    left_shift_pressed = right_shift_pressed = false;
    caps_lock = ctrl_pressed = alt_pressed = false;
    extended_scancode = false;

    /* регистрируем обработчик IRQ1 и разрешаем линию */
    (void)irq_register(1, keyboard_irq_handler);
    (void)irq_enable(1);
}

bool keyboard_has_data(void) {
    return count > 0;
}

int keyboard_getchar(void) {
    if (count == 0) {
        return -1;
    }

    /* критическая секция: IRQ может изменить буфер */
    bool irq_was_enabled = interrupts_are_enabled();
    if (irq_was_enabled) {
        interrupts_disable();
    }

    int ch = buffer[tail];
    tail = (tail + 1) & (KEYBOARD_BUFFER_SIZE - 1);
    count--;

    if (irq_was_enabled) {
        interrupts_enable();
    }

    return ch;
}