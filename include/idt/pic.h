/**
 * @file pic.h
 * @brief Драйвер программируемого контроллера прерываний (8259A PIC).
 *
 * PIC состоит из двух каскадированных контроллеров:
 * - master обслуживает IRQ0 - IRQ7;
 * - slave обслуживает IRQ8 - IRQ15 и подключён к линии IRQ2 master.
 *
 * После сброса master выдаёт векторы 0x08..0x0F, а slave — 0x70..0x77.
 * Эти диапазоны пересекаются с исключениями процессора, поэтому
 * при инициализации PIC перепрограммируется на векторы 0x20..0x2F.
 */
#ifndef MONOLITH_IDT_PIC_H
#define MONOLITH_IDT_PIC_H

#include <stdint.h>
#include <stdbool.h>

/** @brief Вектор, на который master PIC выдаёт IRQ0 после remap. */
#define PIC_MASTER_VECTOR 0x20

/** @brief Вектор, на который slave PIC выдаёт IRQ8 после remap. */
#define PIC_SLAVE_VECTOR  0x28

/** @brief Общее количество линий IRQ (master + slave). */
#define PIC_IRQ_COUNT     16

/**
 * @brief Перепрограммирует master и slave PIC.
 *
 * IRQ0 - IRQ7 начинают приходить на векторы 0x20 - 0x27,
 * IRQ8 - IRQ15 — на векторы 0x28 - 0x2F.
 *
 * Прежние маски линий сохраняются. Чтобы гарантированно запретить
 * все прерывания, после вызова используйте pic_mask_all().
 *
 * @note Вызывать при запрещённых прерываниях (IF = 0).
 */
void pic_remap(void);

/**
 * @brief Маскирует все линии IRQ на master и slave PIC.
 *
 * После вызова ни один IRQ не будет доставлен процессору, пока
 * соответствующая линия не будет размаскирована через pic_set_mask().
 *
 * @note Вызывать при запрещённых прерываниях (IF = 0) или до первого sti.
 */
void pic_mask_all(void);

/**
 * @brief Инициализирует PIC: выполняет remap и маскирует все линии.
 *
 * @note Вызывать при запрещённых прерываниях (IF = 0).
 */
void pic_init(void);

/**
 * @brief Устанавливает или снимает маску с одной линии IRQ.
 *
 * @param irq    Номер линии IRQ (0 - 15).
 * @param masked true — замаскировать линию, false — разрешить.
 *
 * @return true, если линия существует и маска обновлена;
 *         false, если irq >= PIC_IRQ_COUNT.
 *
 * @note Функция защищает read-modify-write маски: сохраняет состояние IF,
 *       выполняет cli и восстанавливает IF после записи.
 *
 * @note При размаскировании IRQ8 - IRQ15 каскадная линия IRQ2
 *       размаскируется автоматически.
 */
bool pic_set_mask(uint8_t irq, bool masked);

/**
 * @brief Возвращает текущее состояние масок обоих PIC.
 *
 * @return Младший байт — маска master (IRQ0 - IRQ7),
 *         старший байт — маска slave (IRQ8 - IRQ15).
 *         Установленный бит означает, что линия замаскирована.
 */
uint16_t pic_get_mask(void);

/**
 * @brief Отправляет EOI (End Of Interrupt) в PIC.
 *
 * Для IRQ8 - IRQ15 EOI сначала отправляется в slave, затем в master.
 * Для IRQ0 - IRQ7 — только в master.
 *
 * @param irq Номер линии IRQ (0..15).
 *
 * @return true, если EOI отправлен; false, если irq >= PIC_IRQ_COUNT.
 */
bool pic_eoi(uint8_t irq);

/**
 * @brief Отправляет EOI только в master PIC.
 *
 * Используется для ложного IRQ15: slave EOI не требует, но master
 * должен получить подтверждение, иначе каскадная линия останется
 * занятой.
 */
void pic_eoi_master(void);

/**
 * @brief Проверяет, является ли IRQ7 или IRQ15 ложным.
 *
 * Ложные прерывания возникают из-за гонок внутри 8259A. Для IRQ7
 * читается ISR master, для IRQ15 - ISR slave. Если соответствующий
 * бит не установлен, прерывание ложное.
 *
 * @param irq Номер линии IRQ.
 *
 * @return true для ложного IRQ7/IRQ15; false для остальных линий
 *         или если прерывание не ложное.
 *
 * @note Для ложного IRQ15 вызывающий код должен отправить EOI только
 *       в master PIC.
 */
bool pic_is_spurious(uint8_t irq);

#endif /* MONOLITH_IDT_PIC_H */
