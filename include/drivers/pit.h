#ifndef MONOLITH_DRIVERS_PIT_H
#define MONOLITH_DRIVERS_PIT_H

#include <stdint.h>

#define PIT_TARGET_FREQUENCY_HZ 1000

void pit_initialize(uint32_t frequency_hz);
uint64_t timer_get_ticks(void);
void sleep_ms(uint64_t milliseconds_to_wait);

#endif /* MONOLITH_DRIVERS_PIT_H */
