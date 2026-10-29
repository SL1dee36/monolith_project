#ifndef MONOLITH_DRIVERS_KEYBOARD_H
#define MONOLITH_DRIVERS_KEYBOARD_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#define KEYBOARD_BUFFER_CAPACITY 128

void keyboard_initialize(void);
bool keyboard_has_char(void);
char keyboard_getchar(void);
bool keyboard_is_ctrl_pressed(void);
size_t console_readline(char *output_buffer, size_t maximum_buffer_size);

#endif /* MONOLITH_DRIVERS_KEYBOARD_H */
