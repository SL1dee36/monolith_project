#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include "lib/string.h"

/* Итерации 1-3: kstrlen */
static void test_kstrlen(void) {
    assert(kstrlen("") == 0);
    assert(kstrlen("monolith") == 8);
    assert(kstrlen("a\0b") == 1);
    assert(kstrlen(NULL) == 0);
}

/* Итерации 4-6: kstrcmp */
static void test_kstrcmp(void) {
    assert(kstrcmp("", "") == 0);
    assert(kstrcmp("abc", "abc") == 0);
    assert(kstrcmp("abc", "abd") < 0);
    assert(kstrcmp("abd", "abc") > 0);
    assert(kstrcmp("ab", "abc") < 0);
    assert(kstrcmp("abc", "ab") > 0);
    assert(kstrcmp(NULL, NULL) == 0);
    assert(kstrcmp(NULL, "a") < 0);
    assert(kstrcmp("a", NULL) > 0);
    /* Байты >= 0x80 сравниваются как unsigned */
    assert(kstrcmp("\x80", "\x7F") > 0);
}

/* Итерация 7: kstrncmp */
static void test_kstrncmp(void) {
    assert(kstrncmp("abcdef", "abcxyz", 3) == 0);
    assert(kstrncmp("abcdef", "abcxyz", 4) < 0);
    assert(kstrncmp("a", "b", 0) == 0);
    assert(kstrncmp("ab", "abc", 5) < 0);
    assert(kstrncmp(NULL, "a", 2) < 0);
    /* n больше длины строк: остановка на '\0' */
    assert(kstrncmp("ab", "ab", 100) == 0);
    assert(kstrncmp("\x80", "\x7F", 1) > 0);
}

/* Итерации 8-9: kmemset */
static void test_kmemset(void) {
    uint8_t buf[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    assert(kmemset(buf, 0xAA, 5) == buf);
    for (size_t i = 0; i < 5; i++) {
        assert(buf[i] == 0xAA);
    }
    assert(buf[5] == 6);

    assert(kmemset(NULL, 0x11, 4) == NULL);
    assert(kmemset(buf, 0xFF, 0) == buf);
    assert(buf[5] == 6);
}

/* Итерации 10-11: kmemcpy */
static void test_kmemcpy(void) {
    const uint8_t src[5] = {10, 20, 30, 40, 50};
    uint8_t dst[5] = {0};

    assert(kmemcpy(dst, src, 5) == dst);
    for (size_t i = 0; i < 5; i++) {
        assert(dst[i] == src[i]);
    }

    assert(kmemcpy(NULL, src, 5) == NULL);
    assert(kmemcpy(dst, NULL, 5) == dst);
    dst[0] = 99;
    assert(kmemcpy(dst, src, 0) == dst);
    assert(dst[0] == 99);
}

/* Итерации 12-13: kmemmove */
static void test_kmemmove(void) {
    char buf1[10] = "abcdef";
    /* Перекрытие: dest < src (сдвиг влево) */
    assert(kmemmove(buf1, buf1 + 2, 5) == buf1); /* копируем "cdef\0" */
    assert(kstrcmp(buf1, "cdef") == 0);

    char buf2[10] = "abcdef";
    /* Перекрытие: dest > src (сдвиг вправо) */
    assert(kmemmove(buf2 + 2, buf2, 4) == buf2 + 2);
    assert(kmemcmp(buf2, "ababcd", 6) == 0);

    /* Самоприсваивание и NULL */
    assert(kmemmove(buf2, buf2, 4) == buf2);
    assert(kmemmove(NULL, buf2, 4) == NULL);

    /* Нулевая длина при перекрытии ничего не меняет */
    assert(kmemmove(buf2 + 1, buf2, 0) == buf2 + 1);
    assert(kmemcmp(buf2, "ababcd", 6) == 0);
}

/* Итерации 14-15: kmemcmp */
static void test_kmemcmp(void) {
    const uint8_t a[4] = {1, 2, 3, 4};
    const uint8_t b[4] = {1, 2, 3, 4};
    const uint8_t c[4] = {1, 2, 4, 4};
    const uint8_t high[1] = {0x80};
    const uint8_t low[1]  = {0x7F};

    assert(kmemcmp(a, b, 4) == 0);
    assert(kmemcmp(a, c, 4) < 0);
    assert(kmemcmp(c, a, 4) > 0);
    assert(kmemcmp(a, c, 2) == 0);
    assert(kmemcmp(high, low, 1) > 0);
    assert(kmemcmp(a, c, 0) == 0);
    assert(kmemcmp(NULL, NULL, 3) == 0);
    assert(kmemcmp(NULL, a, 3) < 0);
    assert(kmemcmp(a, NULL, 3) > 0);
}

int main(void) {
    test_kstrlen();
    test_kstrcmp();
    test_kstrncmp();
    test_kmemset();
    test_kmemcpy();
    test_kmemmove();
    test_kmemcmp();

    printf("[PASS] All 15 TDD iterations (7 test suites) passed!\n");
    return 0;
}
