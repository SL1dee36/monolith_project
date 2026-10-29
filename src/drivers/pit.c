#include "drivers/pit.h"
#include "arch/x86_64/io.h"
#include "arch/x86_64/idt.h"
#include "arch/x86_64/pic.h"
#include "lib/kprintf.h"

#define PIT_DATA_PORT_CHANNEL0  0x40
#define PIT_COMMAND_PORT        0x43
#define PIT_BASE_FREQUENCY_HZ   1193182
#define PIT_COMMAND_SQUARE_WAVE 0x36

static volatile uint64_t system_ticks_counter = 0;

static void pit_interrupt_handler(const interrupt_frame_t *frame) {
    (void)frame;
    system_ticks_counter++;
    pic_send_end_of_interrupt(0);
}

void pit_initialize(uint32_t frequency_hz) {
    uint16_t divisor = (uint16_t)(PIT_BASE_FREQUENCY_HZ / frequency_hz);

    port_byte_out(PIT_COMMAND_PORT, PIT_COMMAND_SQUARE_WAVE);
    port_byte_out(PIT_DATA_PORT_CHANNEL0, (uint8_t)(divisor & 0xFF));
    port_byte_out(PIT_DATA_PORT_CHANNEL0, (uint8_t)((divisor >> 8) & 0xFF));

    idt_register_handler(PIC_REMAP_OFFSET_MASTER + 0, pit_interrupt_handler);
    pic_unmask_irq(0);

    kprintf("[OK] PIT: Initialized at %u Hz (1 ms tick on IRQ0)\n", frequency_hz);
}

uint64_t timer_get_ticks(void) {
    return system_ticks_counter;
}

void sleep_ms(uint64_t milliseconds_to_wait) {
    uint64_t target_tick = system_ticks_counter + milliseconds_to_wait;
    while (system_ticks_counter < target_tick) {
        /* Процессор переходит в режим ожидания прерывания, экономя такты */
        __asm__ volatile ("hlt");
    }
}
