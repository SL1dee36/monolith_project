#ifndef MONOLITH_GDT_GDT_H
#define MONOLITH_GDT_GDT_H

#include <stdint.h>

/**
 * @file gdt.h
 * @brief Глобальная таблица дескрипторов (GDT) для режима x86-64 (long mode).
 *
 * В long mode сегментация почти выключена: base и limit у CS/DS/ES/SS
 * игнорируются. GDT нужна по трём причинам:
 *   1. CS задаёт режим (бит L = 64-битный код) и текущий уровень привилегий;
 *   2. SS должен ссылаться на валидный writable data-сегмент
 *      (или быть null в ring0), иначе iretq упадёт в #GP;
 *   3. позже здесь будет TSS (IST-стеки, RSP0).
 *
 * Пока мы живём на GDT Limine, мы зависим от памяти, которая принадлежит
 * загрузчику (bootloader-reclaimable) и может быть переиспользована.
 */

/**
 * @brief Индексы дескрипторов в таблице GDT.
 *
 * Порядок не случайный — его диктует syscall/sysret:
 *   - syscall: CS = STAR[47:32],      SS = STAR[47:32] + 8   -> kcode, kdata
 *   - sysret:  CS = STAR[63:48] + 16, SS = STAR[63:48] + 8   -> ucode, udata
 * Значит, kdata должен идти сразу за kcode, а udata — перед ucode.
 */
enum {
    GDT_IDX_NULL        = 0, /**< Нулевой дескриптор (обязателен по спецификации x86) */
    GDT_IDX_KERNEL_CODE = 1, /**< Сегмент кода ядра (Ring 0) */
    GDT_IDX_KERNEL_DATA = 2, /**< Сегмент данных ядра (Ring 0) */
    GDT_IDX_USER_DATA   = 3, /**< Сегмент данных пользователя (Ring 3) */
    GDT_IDX_USER_CODE   = 4, /**< Сегмент кода пользователя (Ring 3) */
    GDT_ENTRIES         = 5  /**< Общее число записей; TSS (16 байт = 2 слота) добавится сюда */
};

/**
 * @brief Формирует 16-битный селектор сегмента.
 *
 * Селектор = индекс * 8 | TI(0 = GDT) | RPL.
 *
 * @param idx Индекс дескриптора в GDT.
 * @param rpl Запрашиваемый уровень привилегий (Requested Privilege Level, 0..3).
 */
#define GDT_SELECTOR(idx, rpl) ((uint16_t)(((idx) << 3) | (rpl)))

/** @brief Селектор сегмента кода ядра (0x08). */
#define GDT_KERNEL_CODE GDT_SELECTOR(GDT_IDX_KERNEL_CODE, 0)

/** @brief Селектор сегмента данных ядра (0x10). */
#define GDT_KERNEL_DATA GDT_SELECTOR(GDT_IDX_KERNEL_DATA, 0)

/** @brief Селектор сегмента данных пользователя (0x1B). */
#define GDT_USER_DATA   GDT_SELECTOR(GDT_IDX_USER_DATA,   3)

/** @brief Селектор сегмента кода пользователя (0x23). */
#define GDT_USER_CODE   GDT_SELECTOR(GDT_IDX_USER_CODE,   3)

/**
 * @brief Формат регистра GDTR для инструкции lgdt.
 */
typedef struct {
    uint16_t limit; /**< Размер таблицы GDT в байтах минус 1 */
    uint64_t base;  /**< Линейный базовый адрес таблицы GDT */
} __attribute__((packed)) gdtr_t;

/**
 * @brief Инициализирует GDT ядра и загружает регистр GDTR.
 */
void gdt_init(void);

/**
 * @brief Загружает регистр GDTR (`lgdt`) и перезагружает все сегментные регистры.
 *
 * @param gdtr     Указатель на структуру GDTR.
 * @param code_sel Селектор сегмента кода для загрузки в CS.
 * @param data_sel Селектор сегмента данных для загрузки в DS, ES, FS, GS, SS.
 */
void gdt_load(const gdtr_t *gdtr, uint16_t code_sel, uint16_t data_sel);

#endif


