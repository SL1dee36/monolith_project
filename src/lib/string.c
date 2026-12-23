/**
 * @file string.c
 * @brief Реализация базовых функций работы со строками и блоками памяти для ядра.
 *
 * @details
 * Зачем нужен этот файл:
 *   Реализует побайтовые операции над строками и буферами памяти с защитным
 *   программированием: все функции безопасно обрабатывают `NULL`-указатели и нулевые
 *   длины (`n == 0`), не вызывая падения ядра (Page Fault).
 *
 * Как это работает:
 *   - `kstrcmp` и `kstrncmp` приводят символы к `unsigned char`, чтобы корректно сравнивать
 *     байты со старшим битом `>= 128` согласно стандарту C.
 *   - `kmemmove` при `dest > src` копирует байты с конца массива к началу, чтобы не
 *     перезаписать ещё не прочитанные исходные данные при перекрытии областей.
 *
 * Словарь терминов для разработчика:
 *   - **Перекрытие областей памяти (Overlap)**: ситуация, когда целевой буфер `dest`
 *     начинается внутри исходного буфера `src .. src + n`.
 */

#include "lib/string.h"

// Единое сравнение двух указателей при наличии NULL.
static int cmp_nullable_ptrs(const void *p1, const void *p2, int *handled) {
    if (p1 == p2) {
        *handled = 1;
        return 0;
    }
    if (p1 == NULL) {
        *handled = 1;
        return -1;
    }
    if (p2 == NULL) {
        *handled = 1;
        return 1;
    }
    *handled = 0;
    return 0;
}

size_t kstrlen(const char *s) {
    if (s == NULL) {
        return 0;
    }
    size_t len = 0;
    while (s[len] != '\0') {
        len++;
    }
    return len;
}

int kstrcmp(const char *s1, const char *s2) {
    int handled = 0;
    int null_cmp = cmp_nullable_ptrs(s1, s2, &handled);
    if (handled) {
        return null_cmp;
    }

    const unsigned char *p1 = (const unsigned char *)s1;
    const unsigned char *p2 = (const unsigned char *)s2;
    while (*p1 != '\0' && *p1 == *p2) {
        p1++;
        p2++;
    }
    return (int)*p1 - (int)*p2;
}

int kstrncmp(const char *s1, const char *s2, size_t n) {
    if (n == 0) {
        return 0;
    }

    int handled = 0;
    int null_cmp = cmp_nullable_ptrs(s1, s2, &handled);
    if (handled) {
        return null_cmp;
    }

    const unsigned char *p1 = (const unsigned char *)s1;
    const unsigned char *p2 = (const unsigned char *)s2;
    while (n > 0 && *p1 != '\0' && *p1 == *p2) {
        p1++;
        p2++;
        n--;
    }
    if (n == 0) {
        return 0;
    }
    return (int)*p1 - (int)*p2;
}

void *kmemset(void *dest, int c, size_t n) {
    if (dest == NULL || n == 0) {
        return dest;
    }

    uint8_t *d = (uint8_t *)dest;
    uint8_t val = (uint8_t)c;
    for (size_t i = 0; i < n; i++) {
        d[i] = val;
    }
    return dest;
}

void *kmemcpy(void *dest, const void *src, size_t n) {
    if (dest == NULL || src == NULL || n == 0) {
        return dest;
    }

    uint8_t *d = (uint8_t *)dest;
    const uint8_t *s = (const uint8_t *)src;
    for (size_t i = 0; i < n; i++) {
        d[i] = s[i];
    }
    return dest;
}

void *kmemmove(void *dest, const void *src, size_t n) {
    if (dest == NULL || src == NULL || n == 0 || dest == src) {
        return dest;
    }

    uint8_t *d = (uint8_t *)dest;
    const uint8_t *s = (const uint8_t *)src;

    if (d < s) {
        return kmemcpy(dest, src, n);
    }

    // Копируем с конца, чтобы не затереть ещё не прочитанные байты при d > s.
    while (n > 0) {
        n--;
        d[n] = s[n];
    }
    return dest;
}

int kmemcmp(const void *s1, const void *s2, size_t n) {
    if (n == 0) {
        return 0;
    }

    int handled = 0;
    int null_cmp = cmp_nullable_ptrs(s1, s2, &handled);
    if (handled) {
        return null_cmp;
    }

    const uint8_t *p1 = (const uint8_t *)s1;
    const uint8_t *p2 = (const uint8_t *)s2;
    for (size_t i = 0; i < n; i++) {
        if (p1[i] != p2[i]) {
            return (int)p1[i] - (int)p2[i];
        }
    }
    return 0;
}
