#ifndef MONOLITH_TEST_IDT_H
#define MONOLITH_TEST_IDT_H
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Непрозрачный кадр: драйвер не обращается к его полям. */
typedef struct interrupt_frame interrupt_frame_t;
typedef void (*isr_handler_t)(interrupt_frame_t *);
void idt_register_handler(uint8_t vector, isr_handler_t handler);
bool interrupts_are_enabled(void);
void interrupts_disable(void);
void interrupts_enable(void);
#ifdef __cplusplus
}
#endif
#endif
