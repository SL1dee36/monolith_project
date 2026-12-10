#include "idt/irq.h"

#include "idt/idt.h"
#include "idt/pic.h"
#include "lib/conv.h"

static isr_handler_t irq_handlers[PIC_IRQ_COUNT];

static void irq_print_unhandled(uint8_t irq) {
    char buf[CONV_DEC_STR_MAX];

    serial_print("[WARN] Unhandled IRQ ");
    if (conv_u64_to_dec((uint64_t)irq, buf, sizeof(buf)) > 0U) {
        serial_print(buf);
    }
    serial_print("\n");
}

void irq_init(void) {
    interrupts_disable();

    for (uint8_t irq = 0U; irq < PIC_IRQ_COUNT; ++irq) {
        irq_handlers[irq] = NULL;
        idt_register_handler((uint8_t)(PIC_MASTER_VECTOR + irq), irq_dispatch);
    }

    pic_init();
}

bool irq_register(uint8_t irq, isr_handler_t handler) {
    if (irq >= PIC_IRQ_COUNT) {
        return false;
    }

    bool interrupts_were_enabled = interrupts_are_enabled();
    interrupts_disable();
    irq_handlers[irq] = handler;
    if (interrupts_were_enabled) {
        interrupts_enable();
    }

    return true;
}

bool irq_enable(uint8_t irq) {
    return pic_set_mask(irq, false);
}

bool irq_disable(uint8_t irq) {
    return pic_set_mask(irq, true);
}

void irq_dispatch(interrupt_frame_t *frame) {
    if (frame == NULL) {
        return;
    }

    if (frame->vector < PIC_MASTER_VECTOR || frame->vector >= (uint64_t)PIC_MASTER_VECTOR + PIC_IRQ_COUNT) {
        return;
    }

    uint8_t irq = (uint8_t)(frame->vector - PIC_MASTER_VECTOR);

    if (pic_is_spurious(irq)) {
        if (irq == 15U) {
            pic_eoi_master();
        }
        return;
    }

    if (irq_handlers[irq] != NULL) {
        irq_handlers[irq](frame);
        return;
    }

    irq_print_unhandled(irq);
    (void)pic_eoi(irq);
}
