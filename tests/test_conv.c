#include <stdio.h>
#include <string.h>
#include <stdint.h>

#include "lib/conv.h"

static int g_failures = 0;
static int g_checks = 0;

#define CHECK(cond)                                                         \
    do {                                                                    \
        g_checks++;                                                         \
        if (!(cond)) {                                                      \
            g_failures++;                                                   \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);          \
        }                                                                   \
    } while (0)

#define CHECK_STR(actual, expected)                                         \
    do {                                                                    \
        g_checks++;                                                         \
        if (strcmp((actual), (expected)) != 0) {                            \
            g_failures++;                                                   \
            printf("FAIL %s:%d: expected \"%s\", got \"%s\"\n",             \
                   __FILE__, __LINE__, (expected), (actual));               \
        }                                                                   \
    } while (0)

// ---- helpers ---------------------------------------------------------------

// Буфер с "канарейками" по краям: проверяем, что функция не пишет лишнего.
#define CANARY 0x7E
static void fill_canary(char *buf, size_t n) { memset(buf, CANARY, n); }

static int canary_intact(const char *buf, size_t from, size_t to) {
    for (size_t i = from; i < to; i++) {
        if ((unsigned char)buf[i] != CANARY) return 0;
    }
    return 1;
}

// ---- conv_u64_to_hex -------------------------------------------------------

static void test_u64_to_hex_basic(void) {
    char buf[CONV_HEX_STR_MAX + 8];

    struct { uint64_t v; const char *s; } cases[] = {
        { 0,                  "0x0" },
        { 1,                  "0x1" },
        { 0xF,                "0xF" },
        { 0x10,               "0x10" },
        { 0xFF,               "0xFF" },
        { 0xFFF32AAULL,       "0xFFF32AA" },
        { 0xDEADBEEFULL,      "0xDEADBEEF" },
        { 0x0123456789ABCDEFULL, "0x123456789ABCDEF" }, // без ведущего нуля
        { UINT64_MAX,         "0xFFFFFFFFFFFFFFFF" },
    };

    for (size_t i = 0; i < sizeof(cases)/sizeof(cases[0]); i++) {
        fill_canary(buf, sizeof(buf));
        size_t n = conv_u64_to_hex(cases[i].v, buf, sizeof(buf));
        CHECK_STR(buf, cases[i].s);
        CHECK(n == strlen(cases[i].s));
        // канарейки после записанной строки целы
        CHECK(canary_intact(buf, n + 1, sizeof(buf)));
    }
}

static void test_u64_to_hex_errors(void) {
    char buf[CONV_HEX_STR_MAX + 8];

    // NULL-буфер
    CHECK(conv_u64_to_hex(123, NULL, 10) == 0);

    // size == 0
    fill_canary(buf, sizeof(buf));
    CHECK(conv_u64_to_hex(123, buf, 0) == 0);
    CHECK(canary_intact(buf, 0, sizeof(buf))); // ничего не записано

    // не хватает места: "0x0" требует 4 байта (0x0 + '\0')
    fill_canary(buf, sizeof(buf));
    CHECK(conv_u64_to_hex(0, buf, 3) == 0);
    CHECK(buf[0] == '\0');

    // ровно хватает для "0x0": 4 байта
    fill_canary(buf, sizeof(buf));
    CHECK(conv_u64_to_hex(0, buf, 4) == 3);
    CHECK_STR(buf, "0x0");

    // не хватает 1 байта для UINT64_MAX: нужно 2 + 16 + 1 = 19
    fill_canary(buf, sizeof(buf));
    CHECK(conv_u64_to_hex(UINT64_MAX, buf, 18) == 0);
    CHECK(buf[0] == '\0');

    // ровно хватает для UINT64_MAX: 19 байт
    fill_canary(buf, sizeof(buf));
    CHECK(conv_u64_to_hex(UINT64_MAX, buf, 19) == 18);
    CHECK_STR(buf, "0xFFFFFFFFFFFFFFFF");

    // CONV_HEX_STR_MAX должен вмещать максимальный результат + '\0'
    CHECK(CONV_HEX_STR_MAX >= 19);
}

// ---- conv_u64_to_dec -------------------------------------------------------

static void test_u64_to_dec_basic(void) {
    char buf[CONV_DEC_STR_MAX + 8];

    struct { uint64_t v; const char *s; } cases[] = {
        { 0,                    "0" },
        { 1,                    "1" },
        { 9,                    "9" },
        { 10,                   "10" },
        { 99,                   "99" },
        { 100,                  "100" },
        { 1234567890ULL,        "1234567890" },
        { 18446744073709551615ULL, "18446744073709551615" }, // UINT64_MAX
    };

    for (size_t i = 0; i < sizeof(cases)/sizeof(cases[0]); i++) {
        fill_canary(buf, sizeof(buf));
        size_t n = conv_u64_to_dec(cases[i].v, buf, sizeof(buf));
        CHECK_STR(buf, cases[i].s);
        CHECK(n == strlen(cases[i].s));
        CHECK(canary_intact(buf, n + 1, sizeof(buf)));
    }
}

static void test_u64_to_dec_errors(void) {
    char buf[CONV_DEC_STR_MAX + 8];

    CHECK(conv_u64_to_dec(123, NULL, 10) == 0);

    fill_canary(buf, sizeof(buf));
    CHECK(conv_u64_to_dec(123, buf, 0) == 0);
    CHECK(canary_intact(buf, 0, sizeof(buf)));

    // "0" требует 2 байта
    fill_canary(buf, sizeof(buf));
    CHECK(conv_u64_to_dec(0, buf, 1) == 0);
    CHECK(buf[0] == '\0');

    fill_canary(buf, sizeof(buf));
    CHECK(conv_u64_to_dec(0, buf, 2) == 1);
    CHECK_STR(buf, "0");

    // UINT64_MAX: 20 цифр + '\0' = 21 байт
    fill_canary(buf, sizeof(buf));
    CHECK(conv_u64_to_dec(UINT64_MAX, buf, 20) == 0);
    CHECK(buf[0] == '\0');

    fill_canary(buf, sizeof(buf));
    CHECK(conv_u64_to_dec(UINT64_MAX, buf, 21) == 20);
    CHECK_STR(buf, "18446744073709551615");

    CHECK(CONV_DEC_STR_MAX >= 21);
}

// ---- conv_i64_to_dec -------------------------------------------------------

static void test_i64_to_dec_basic(void) {
    char buf[CONV_DEC_STR_MAX + 8];

    struct { int64_t v; const char *s; } cases[] = {
        { 0,                    "0" },
        { 1,                    "1" },
        { -1,                   "-1" },
        { 9,                    "9" },
        { -9,                   "-9" },
        { 10,                   "10" },
        { -10,                  "-10" },
        { 1234567890LL,         "1234567890" },
        { -1234567890LL,        "-1234567890" },
        { INT64_MAX,            "9223372036854775807" },
        { INT64_MIN,            "-9223372036854775808" }, // критичный кейс
        { -9223372036854775807LL - 1, "-9223372036854775808" },
    };

    for (size_t i = 0; i < sizeof(cases)/sizeof(cases[0]); i++) {
        fill_canary(buf, sizeof(buf));
        size_t n = conv_i64_to_dec(cases[i].v, buf, sizeof(buf));
        CHECK_STR(buf, cases[i].s);
        CHECK(n == strlen(cases[i].s));
        CHECK(canary_intact(buf, n + 1, sizeof(buf)));
    }
}

static void test_i64_to_dec_errors(void) {
    char buf[CONV_DEC_STR_MAX + 8];

    CHECK(conv_i64_to_dec(123, NULL, 10) == 0);

    fill_canary(buf, sizeof(buf));
    CHECK(conv_i64_to_dec(123, buf, 0) == 0);
    CHECK(canary_intact(buf, 0, sizeof(buf)));

    // "0" требует 2 байта
    fill_canary(buf, sizeof(buf));
    CHECK(conv_i64_to_dec(0, buf, 1) == 0);
    CHECK(buf[0] == '\0');

    fill_canary(buf, sizeof(buf));
    CHECK(conv_i64_to_dec(0, buf, 2) == 1);
    CHECK_STR(buf, "0");

    // "-1" требует 3 байта
    fill_canary(buf, sizeof(buf));
    CHECK(conv_i64_to_dec(-1, buf, 2) == 0);
    CHECK(buf[0] == '\0');

    fill_canary(buf, sizeof(buf));
    CHECK(conv_i64_to_dec(-1, buf, 3) == 2);
    CHECK_STR(buf, "-1");

    // INT64_MIN: "-" + 19 цифр + '\0' = 21 байт
    fill_canary(buf, sizeof(buf));
    CHECK(conv_i64_to_dec(INT64_MIN, buf, 20) == 0);
    CHECK(buf[0] == '\0');

    fill_canary(buf, sizeof(buf));
    CHECK(conv_i64_to_dec(INT64_MIN, buf, 21) == 20);
    CHECK_STR(buf, "-9223372036854775808");

    // INT64_MAX: 19 цифр + '\0' = 20 байт
    fill_canary(buf, sizeof(buf));
    CHECK(conv_i64_to_dec(INT64_MAX, buf, 19) == 0);
    CHECK(buf[0] == '\0');

    fill_canary(buf, sizeof(buf));
    CHECK(conv_i64_to_dec(INT64_MAX, buf, 20) == 19);
    CHECK_STR(buf, "9223372036854775807");
}

// ---- main ------------------------------------------------------------------

int main(void) {
    test_u64_to_hex_basic();
    test_u64_to_hex_errors();

    test_u64_to_dec_basic();
    test_u64_to_dec_errors();

    test_i64_to_dec_basic();
    test_i64_to_dec_errors();

    printf("\n%d checks, %d failure(s)\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}