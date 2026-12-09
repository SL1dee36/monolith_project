#include "idt/pic.h"
#include "idt/idt.h"
#include "arch/io.h"

#define PIC1_COMMAND 0x20
#define PIC1_DATA    0x21
#define PIC2_COMMAND 0xA0
#define PIC2_DATA    0xA1

#define PIC_ICW1_INIT           0x11  /* ICW1: инициализация + ICW4 будет */
#define PIC_ICW3_MASTER_CASCADE 0x04  /* ICW3 master: slave подключён к IRQ2 */
#define PIC_ICW3_SLAVE_CASCADE  0x02  /* ICW3 slave: идентификатор каскада */
#define PIC_ICW4_8086           0x01  /* ICW4: режим 8086/88 */
#define PIC_EOI_COMMAND         0x20  /* OCW2: End Of Interrupt */
#define PIC_OCW3_READ_ISR       0x0B  /* OCW3: читать In-Service Register */
#define PIC_IRQ_PER_CHIP        8     /* Линий IRQ на одном контроллере */
#define PIC_CASCADE_IRQ         2     /* IRQ2 master — каскад для slave */
#define PIC_ISR_IRQ7_MASK       0x80  /* Бит IRQ7 в ISR каждого PIC */
#define PIC_ALL_IRQS_MASKED     0xFF  /* Все линии замаскированы */

static void pic_write(uint16_t port, uint8_t value)
{
    outb(value, port);
    io_wait();
}

void pic_remap(void)
{
    uint8_t master_mask = inb(PIC1_DATA);
    uint8_t slave_mask = inb(PIC2_DATA);

    // ICW1.
    pic_write(PIC1_COMMAND, PIC_ICW1_INIT);
    pic_write(PIC2_COMMAND, PIC_ICW1_INIT);

    // ICW2: новые базовые векторы для master и slave.
    pic_write(PIC1_DATA, PIC_MASTER_VECTOR);
    pic_write(PIC2_DATA, PIC_SLAVE_VECTOR);

    // ICW3: slave подключён к линии IRQ2 master.
    pic_write(PIC1_DATA, PIC_ICW3_MASTER_CASCADE);
    pic_write(PIC2_DATA, PIC_ICW3_SLAVE_CASCADE);

    // ICW4: режим 8086/88.
    pic_write(PIC1_DATA, PIC_ICW4_8086);
    pic_write(PIC2_DATA, PIC_ICW4_8086);

    // Возвращаем маски, которые были до remap.
    outb(master_mask, PIC1_DATA);
    outb(slave_mask, PIC2_DATA);
}

void pic_mask_all(void)
{
    outb(PIC_ALL_IRQS_MASKED, PIC1_DATA);
    outb(PIC_ALL_IRQS_MASKED, PIC2_DATA);
}

void pic_init(void)
{
    pic_remap();
    pic_mask_all();
}

bool pic_set_mask(uint8_t irq, bool masked)
{
    if (irq >= PIC_IRQ_COUNT) {
        return false;
    }

    bool interrupts_were_enabled = interrupts_are_enabled();
    interrupts_disable();

    uint16_t port = (irq < PIC_IRQ_PER_CHIP) ? PIC1_DATA : PIC2_DATA;
    uint8_t bit = (uint8_t)(1u << (irq % PIC_IRQ_PER_CHIP));
    uint8_t mask = inb(port);

    if (masked) {
        mask = (uint8_t)(mask | bit);
    } else {
        mask = (uint8_t)(mask & (uint8_t)~bit);
    }

    outb(mask, port);

    if ((irq >= PIC_IRQ_PER_CHIP) && !masked) {
        uint8_t master_mask = inb(PIC1_DATA);
        uint8_t cascade_bit = (uint8_t)(1u << PIC_CASCADE_IRQ);

        master_mask = (uint8_t)(master_mask & (uint8_t)~cascade_bit);
        outb(master_mask, PIC1_DATA);
    }

    if (interrupts_were_enabled) {
        interrupts_enable();
    }

    return true;
}

uint16_t pic_get_mask(void)
{
    uint16_t master = inb(PIC1_DATA);
    uint16_t slave = inb(PIC2_DATA);

    return (uint16_t)(master | (uint16_t)(slave << 8));
}

bool pic_eoi(uint8_t irq)
{
    if (irq >= PIC_IRQ_COUNT) {
        return false;
    }

    if (irq >= PIC_IRQ_PER_CHIP) {
        outb(PIC_EOI_COMMAND, PIC2_COMMAND);
    }
    pic_eoi_master();

    return true;
}

void pic_eoi_master(void)
{
    outb(PIC_EOI_COMMAND, PIC1_COMMAND);
}

bool pic_is_spurious(uint8_t irq)
{
    if (irq == 7) {
        outb(PIC_OCW3_READ_ISR, PIC1_COMMAND);
        io_wait();
        return (inb(PIC1_COMMAND) & PIC_ISR_IRQ7_MASK) == 0;
    }

    if (irq == 15) {
        outb(PIC_OCW3_READ_ISR, PIC2_COMMAND);
        io_wait();
        return (inb(PIC2_COMMAND) & PIC_ISR_IRQ7_MASK) == 0;
    }

    return false;
}
