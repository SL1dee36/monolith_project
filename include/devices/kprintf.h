#ifndef MONOLITH_DEVICES_KPRINTF_H
#define MONOLITH_DEVICES_KPRINTF_H

/**
 * @brief Вывод одного символа.
 */
void kputc(char c);

/**
 * @brief Вывод строки.
 */
void kprint(const char *str);

/**
 * @brief Форматированный вывод.
 *
 * Поддерживаемые форматы:
 * %c, %s, %d, %i, %u, %x, %X, %p, %%.
 *
 * Модификаторы целочисленных форматов:
 * l, ll, z.
 */
void kprintf(const char *format, ...)
    __attribute__((format(printf, 1, 2)));

#endif /* MONOLITH_DEVICES_KPRINTF_H */

