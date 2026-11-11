#ifndef MONOLITH_GDT_GDT_H
#define MONOLITH_GDT_GDT_H

#include <stdint.h>

/*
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

/*
 * Индексы дескрипторов. Порядок не случайный — его диктует syscall/sysret:
 *   syscall: CS = STAR[47:32],      SS = STAR[47:32] + 8   -> kcode, kdata
 *   sysret:  CS = STAR[63:48] + 16, SS = STAR[63:48] + 8   -> ucode, udata
 * Значит, kdata должен идти сразу за kcode, а udata — перед ucode.
 */
enum {
    GDT_IDX_NULL        = 0,
    GDT_IDX_KERNEL_CODE = 1,
    GDT_IDX_KERNEL_DATA = 2,
    GDT_IDX_USER_DATA   = 3,
    GDT_IDX_USER_CODE   = 4,
    GDT_ENTRIES         = 5  /* TSS (16 байт = 2 слота) добавится сюда */
};

/* Селектор = индекс * 8 | TI(0 = GDT) | RPL */
#define GDT_SELECTOR(idx, rpl) ((uint16_t)(((idx) << 3) | (rpl)))

#define GDT_KERNEL_CODE GDT_SELECTOR(GDT_IDX_KERNEL_CODE, 0) /* 0x08 */
#define GDT_KERNEL_DATA GDT_SELECTOR(GDT_IDX_KERNEL_DATA, 0) /* 0x10 */
#define GDT_USER_DATA   GDT_SELECTOR(GDT_IDX_USER_DATA,   3) /* 0x1B */
#define GDT_USER_CODE   GDT_SELECTOR(GDT_IDX_USER_CODE,   3) /* 0x23 */

typedef struct {
    uint16_t limit;
    uint64_t base;
} __attribute__((packed)) gdtr_t;

void gdt_init(void);

/* src/gdt/gdt.S: lgdt + перезагрузка всех сегментных регистров */
void gdt_load(const gdtr_t *gdtr, uint16_t code_sel, uint16_t data_sel);

#endif

