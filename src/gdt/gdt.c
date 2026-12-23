/**
 * @file gdt.c
 * @brief Инициализация и статическая таблица дескрипторов GDT ядра.
 *
 * @details
 * Зачем нужен этот файл:
 *   Формирует в памяти готовую таблицу GDT с 5 дескрипторами (нулевой, код/данные ядра,
 *   данные/код пользователя), собирает 10-байтный указатель `gdtr_t` (размер таблицы минус
 *   1 и её 64-битный адрес) и передаёт его ассемблерной функции `gdt_load()`, которая
 *   загружает таблицу в процессор инструкцией `lgdt` и обновляет сегментные регистры.
 *
 * Как это работает:
 *   - Каждый дескриптор в GDT — это 64-битное число, собранное макросом `GDT_DESC(access, flags)`.
 *   - В 64-битном режиме поля `Base` и `Limit` оставляются нулевыми (CPU их игнорирует).
 *   - Важны только байт доступа (`ACC_P` — присутствует, `ACC_DPL` — кольцо защиты 0 или 3,
 *     `ACC_S` — код/данные, `ACC_E` — исполняемый код, `ACC_RW` — запись/чтение, `ACC_A` —
 *     уже «использован», чтобы CPU не пытался модифицировать константную таблицу) и
 *     флаг `FLG_L` (64-битный сегмент кода).
 *
 * Словарь терминов для разработчика:
 *   - **Дескриптор сегмента**: 8-байтная запись в GDT, описывающая свойства сегмента.
 *   - **GDTR (GDT Register)**: специальный регистр процессора, хранящий адрес и размер GDT.
 *   - **DPL (Descriptor Privilege Level)**: уровень привилегий (0..3), записанный в самом
 *     дескрипторе (кому разрешено использовать этот сегмент).
 *   - **MSR (Model-Specific Register)**: специальные регистры CPU; в x86-64 базы сегментов
 *     `FS` и `GS` (используемые для локальных данных ядра/потоков) задаются через MSR, а не GDT.
 */

#include "gdt/gdt.h"
#include "idt/idt.h" /* serial_print */

/**
 * @name Байт доступа (access byte), биты 40..47 дескриптора
 * @{
 * - `P`   (7)   — сегмент присутствует;
 * - `DPL` (6:5) — уровень привилегий;
 * - `S`   (4)   — 1 = code/data, 0 = системный (TSS, LDT);
 * - `E`   (3)   — 1 = код, 0 = данные;
 * - `RW`  (1)   — для кода: читаемый, для данных: записываемый.
 *                 В long mode CPU это не проверяет, кроме SS: туда можно
 *                 грузить только writable data, поэтому ставим явно.
 * - `A`   (0)   — бит Accessed выставляем сразу: иначе CPU сам запишет его при
 *                 первой загрузке селектора, а это запись в таблицу, которую
 *                 мы считаем константной.
 */
#define ACC_P (1u << 7)                  /**< Бит Present (сегмент в памяти) */
#define ACC_DPL(n) ((uint8_t)((n) << 5)) /**< Уровень привилегий дескриптора (DPL) */
#define ACC_S (1u << 4)                  /**< Тип дескриптора (1 = код/данные) */
#define ACC_E (1u << 3)                  /**< Исполняемый сегмент (1 = код, 0 = данные) */
#define ACC_RW (1u << 1)                 /**< Доступ на чтение (код) или запись (данные) */
#define ACC_A (1u << 0)                  /**< Бит Accessed */
/** @} */

/**
 * @brief Флаг 64-битного сегмента кода (бит L, биты флагов 52..55).
 *
 * Для сегментов данных не имеет смысла.
 * Бит D/B должен быть 0 при L = 1 (комбинация L=1, D=1 зарезервирована).
 * Бит G не нужен: limit в long mode игнорируется.
 */
#define FLG_L (1u << 1)

/**
 * @brief Собирает 64-битный дескриптор сегмента GDT.
 *
 * Base и limit оставляем нулевыми — процессор в 64-битном режиме
 * их не использует (FS/GS база задаётся через MSR, не через GDT).
 *
 * @param access Байт доступа (биты 40..47).
 * @param flags  Ниббл флагов (биты 52..55).
 */
#define GDT_DESC(access, flags) ((uint64_t)(access) << 40 | (uint64_t)(flags) << 52)

/** @brief Статическая таблица дескрипторов GDT. */
static const uint64_t gdt[GDT_ENTRIES] __attribute__((aligned(8))) = {
    [GDT_IDX_NULL] = 0,
    [GDT_IDX_KERNEL_CODE] = GDT_DESC(ACC_P | ACC_DPL(0) | ACC_S | ACC_E | ACC_RW | ACC_A, FLG_L),
    [GDT_IDX_KERNEL_DATA] = GDT_DESC(ACC_P | ACC_DPL(0) | ACC_S | ACC_RW | ACC_A, 0),
    [GDT_IDX_USER_DATA] = GDT_DESC(ACC_P | ACC_DPL(3) | ACC_S | ACC_RW | ACC_A, 0),
    [GDT_IDX_USER_CODE] = GDT_DESC(ACC_P | ACC_DPL(3) | ACC_S | ACC_E | ACC_RW | ACC_A, FLG_L),
};

_Static_assert(sizeof(gdtr_t) == 10, "GDTR must be 2 + 8 bytes");
_Static_assert(GDT_KERNEL_DATA == GDT_KERNEL_CODE + 8, "syscall requires kdata right after kcode");
_Static_assert((GDT_USER_CODE & ~3) == (GDT_USER_DATA & ~3) + 8,
               "sysret requires ucode right after udata");

void gdt_init(void) {
    /*
     * GDTR хранит линейный адрес таблицы. Таблица лежит в образе ядра
     * (higher half), так что адрес остаётся валидным при любой
     * дальнейшей перестройке identity/HHDM-маппингов загрузчика.
     */
    static gdtr_t gdtr;
    gdtr.limit = sizeof(gdt) - 1; /* limit — это последний валидный байт */
    gdtr.base = (uint64_t)(uintptr_t)gdt;

    gdt_load(&gdtr, GDT_KERNEL_CODE, GDT_KERNEL_DATA);

    serial_print("[OK] GDT: kernel descriptors loaded\n");
}
