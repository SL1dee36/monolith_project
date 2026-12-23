/**
 * @file string.h
 * @brief Базовые ядерные функции работы со строками и памятью (`kstrlen`, `kmemcpy`, `kmemset` и др.).
 *
 * @details
 * Зачем нужен этот файл:
 *   Поскольку ядро компилируется без стандартной библиотеки C (`-ffreestanding`),
 *   функции `<string.h>` (`strlen`, `strcmp`, `memset`, `memcpy`, `memmove`, `memcmp`)
 *   недоступны. При этом ядру постоянно нужно обнулять таблицы страниц (PMM/VMM),
 *   копировать записи ACPI/memmap и сравнивать строковые сигнатуры. Префикс `k`
 *   (kernel) явно отличает ядерные реализации от стандартных.
 *
 * Словарь терминов для разработчика:
 *   - **`kmemcpy` vs `kmemmove`**: `kmemcpy` работает быстрее, но требует, чтобы области
 *     памяти `src` и `dest` не перекрывались; `kmemmove` безопасно копирует даже
 *     перекрывающиеся участки памяти (например, при сдвиге строк фреймбуфера).
 */

#ifndef MONOLITH_LIB_STRING_H
#define MONOLITH_LIB_STRING_H

#include <stddef.h>
#include <stdint.h>

// Вычисляет длину нуль-терминированной строки (для NULL возвращает 0).
size_t kstrlen(const char *s);

// Лексикографически сравнивает две строки (беззнаковое сравнение символов).
int kstrcmp(const char *s1, const char *s2);

// Сравнивает не более n символов двух строк.
int kstrncmp(const char *s1, const char *s2, size_t n);

// Заполняет первые n байт области dest значением (uint8_t)c.
void *kmemset(void *dest, int c, size_t n);

// Копирует n байт из непересекающейся области src в dest.
void *kmemcpy(void *dest, const void *src, size_t n);

// Копирует n байт из src в dest (корректно работает при перекрытии областей).
void *kmemmove(void *dest, const void *src, size_t n);

// Побитово сравнивает первые n байт областей s1 и s2.
int kmemcmp(const void *s1, const void *s2, size_t n);

#endif // MONOLITH_LIB_STRING_H
