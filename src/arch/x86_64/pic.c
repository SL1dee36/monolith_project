#include "arch/x86_64/pic.h"
#include "arch/x86_64/io.h"
#include "lib/kprintf.h"

#define PIC_COMMAND_INIT 0x11
#define PIC_MODE_8086    0x01
#define PIC_COMMAND_EOI  0x20

void pic_disable(void) {
    port_byte_out(PIC_MASTER_DATA_PORT, 0xFF);
    port_byte_out(PIC_SLAVE_DATA_PORT, 0xFF);
}

void pic_send_end_of_interrupt(uint8_t irq_line) {
    if (irq_line >= 8) {
        port_byte_out(PIC_SLAVE_COMMAND_PORT, PIC_COMMAND_EOI);
    }
    port_byte_out(PIC_MASTER_COMMAND_PORT, PIC_COMMAND_EOI);
}

void pic_mask_irq(uint8_t irq_line) {
    uint16_t port = PIC_MASTER_DATA_PORT;
    if (irq_line >= 8) {
        port = PIC_SLAVE_DATA_PORT;
        irq_line -= 8;
    }
    uint8_t current_mask = port_byte_in(port);
    port_byte_out(port, (uint8_t)(current_mask | (1 << irq_line)));
}

void pic_unmask_irq(uint8_t irq_line) {
    uint16_t port = PIC_MASTER_DATA_PORT;
    if (irq_line >= 8) {
        port = PIC_SLAVE_DATA_PORT;
        irq_line -= 8;
    }
    uint8_t current_mask = port_byte_in(port);
    port_byte_out(port, (uint8_t)(current_mask & ~(1 << irq_line)));
}

void pic_remap_and_mask(uint8_t master_offset, uint8_t slave_offset) {
    /* Инициализация каскада Master и Slave PIC (ICW1) */
    port_byte_out(PIC_MASTER_COMMAND_PORT, PIC_COMMAND_INIT);
    port_io_wait();
    port_byte_out(PIC_SLAVE_COMMAND_PORT, PIC_COMMAND_INIT);
    port_io_wait();

    /* Установка базовых векторов прерываний (ICW2) */
    port_byte_out(PIC_MASTER_DATA_PORT, master_offset);
    port_io_wait();
    port_byte_out(PIC_SLAVE_DATA_PORT, slave_offset);
    port_io_wait();

    /* Настройка связи Master-Slave через линию IRQ2 (ICW3) */
    port_byte_out(PIC_MASTER_DATA_PORT, 0x04);
    port_io_wait();
    port_byte_out(PIC_SLAVE_DATA_PORT, 0x02);
    port_io_wait();

    /* Включение режима 8086/88 (ICW4) */
    port_byte_out(PIC_MASTER_DATA_PORT, PIC_MODE_8086);
    port_io_wait();
    port_byte_out(PIC_SLAVE_DATA_PORT, PIC_MODE_8086);
    port_io_wait();

    pic_disable();
    kprintf("[OK] PIC 8259: remapped (Master: 0x%x, Slave: 0x%x) and masked\n",
            (uint64_t)master_offset, (uint64_t)slave_offset);
}
