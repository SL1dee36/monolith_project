#include "drivers/pit.h"
#include "arch/io.h"
#include "idt/idt.h"
#include "idt/pic.h"

/** Базовая частота PIT, Гц. */
#define PIT_BASE_FREQUENCY 1193182u

/** Порт данных канала 0. */
#define PIT_CHANNEL0_PORT 0x40

/** Порт управляющего регистра PIT. */
#define PIT_COMMAND_PORT 0x43

/**
 * Channel 0, access mode: low/high byte,
 * operating mode 3, binary counter.
 */
#define PIT_MODE3_COMMAND 0x36

#define PIT_IRQ 0
#define PIT_MIN_DIVISOR 2u
#define PIT_MAX_DIVISOR 65536u
#define MS_PER_SECOND 1000u

/* Состояние таймера. */
static volatile uint64_t ticks = 0;
static uint32_t pit_frequency = 0;

/* Обёртки над существующим API IRQ. */
static void irq_register(uint8_t irq, isr_handler_t handler) {
    idt_register_handler(
        (uint8_t)(PIC_MASTER_VECTOR + irq),
        handler
    );
}

static void irq_enable(uint8_t irq) {
    pic_set_mask(irq, false);
}

/* Обработчик аппаратного прерывания IRQ0. */
static void pit_irq_handler(interrupt_frame_t *frame) {
    (void)frame;

    ticks++;

    pic_eoi(PIT_IRQ);
}

bool pit_init(uint32_t hz) {
    if (hz == 0) {
        return false;
    }

    uint32_t divisor = PIT_BASE_FREQUENCY / hz;

    if (divisor < PIT_MIN_DIVISOR ||
        divisor > PIT_MAX_DIVISOR) {
        return false;
    }

    ticks = 0;
    pit_frequency = hz;

    irq_register(PIT_IRQ, pit_irq_handler);

    /* Настраиваем channel 0 в mode 3. */
    outb(PIT_MODE3_COMMAND, PIT_COMMAND_PORT);

    /* Делитель 65536 кодируется аппаратным значением 0. */
    outb((uint8_t)(divisor & 0xFF), PIT_CHANNEL0_PORT);
    outb((uint8_t)((divisor >> 8) & 0xFF), PIT_CHANNEL0_PORT);

    irq_enable(PIT_IRQ);

    return true;
}

uint64_t timer_get_ticks(void) {
    return ticks;
}

void sleep_ms(uint32_t ms) {
    if (ms == 0) {
        return;
    }

    if (pit_frequency == 0 || !interrupts_are_enabled()) {
        kernel_panic("PIT sleep: invalid timer state", NULL);
    }

    /* Округляем количество тиков вверх. */
    uint64_t ticks_to_wait =
        ((uint64_t)ms * pit_frequency + MS_PER_SECOND - 1)
        / MS_PER_SECOND;

    uint64_t start = timer_get_ticks();

    for (;;) {
        __asm__ volatile("cli" ::: "memory");

        if (timer_get_ticks() - start >= ticks_to_wait) {
            __asm__ volatile("sti" ::: "memory");
            break;
        }

        /*
         * STI и HLT выполняются подряд, чтобы избежать
         * гонки между проверкой ticks и засыпанием CPU.
         */
        __asm__ volatile("sti; hlt" ::: "memory");
    }
}
