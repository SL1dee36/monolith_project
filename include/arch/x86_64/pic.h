#ifndef MONOLITH_ARCH_X86_64_PIC_H
#define MONOLITH_ARCH_X86_64_PIC_H

#include <stdint.h>
#include <stdbool.h>

#define PIC_MASTER_COMMAND_PORT 0x20
#define PIC_MASTER_DATA_PORT    0x21
#define PIC_SLAVE_COMMAND_PORT  0xA0
#define PIC_SLAVE_DATA_PORT     0xA1

#define PIC_REMAP_OFFSET_MASTER 0x20 /* Векторы 32..39 */
#define PIC_REMAP_OFFSET_SLAVE  0x28 /* Векторы 40..47 */

void pic_remap_and_mask(uint8_t master_offset, uint8_t slave_offset);
void pic_disable(void);
void pic_send_end_of_interrupt(uint8_t irq_line);

void pic_mask_irq(uint8_t irq_line);
void pic_unmask_irq(uint8_t irq_line);

#endif /* MONOLITH_ARCH_X86_64_PIC_H */
