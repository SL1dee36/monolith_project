#include "drivers/keyboard.h"
#include "arch/x86_64/io.h"
#include "arch/x86_64/idt.h"
#include "arch/x86_64/pic.h"
#include "drivers/pit.h"
#include "kernel/sync.h"
#include "lib/kprintf.h"

#define PS2_DATA_PORT    0x60
#define PS2_STATUS_PORT  0x64

static char keyboard_ring_buffer[KEYBOARD_BUFFER_CAPACITY];
static size_t ring_buffer_head = 0;
static size_t ring_buffer_tail = 0;
static spinlock_t keyboard_lock = SPINLOCK_INITIALIZER;

static bool shift_pressed = false;
static bool ctrl_pressed = false;
static bool caps_lock_active = false;

static const char scancode_ascii_normal[128] = {
    0, 27, '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', '\b',
    '\t', 'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', '\n',
    0, 'a', 's', 'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', '`',
    0, '\\', 'z', 'x', 'c', 'v', 'b', 'n', 'm', ',', '.', '/', 0,
    '*', 0, ' '
};

static const char scancode_ascii_shifted[128] = {
    0, 27, '!', '@', '#', '$', '%', '^', '&', '*', '(', ')', '_', '+', '\b',
    '\t', 'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', '{', '}', '\n',
    0, 'A', 'S', 'D', 'F', 'G', 'H', 'J', 'K', 'L', ':', '"', '~',
    0, '|', 'Z', 'X', 'C', 'V', 'B', 'N', 'M', '<', '>', '?', 0,
    '*', 0, ' '
};

struct line_buffer_context {
    char *buffer;
    size_t *length;
    size_t capacity;
};

static bool handle_modifier_scancode(uint8_t scancode) {
    if (scancode == 0x2A || scancode == 0x36) {
        shift_pressed = true;
        return true;
    }
    if (scancode == 0xAA || scancode == 0xB6) {
        shift_pressed = false;
        return true;
    }
    if (scancode == 0x1D) {
        ctrl_pressed = true;
        return true;
    }
    if (scancode == 0x9D) {
        ctrl_pressed = false;
        return true;
    }
    if (scancode == 0x3A) {
        caps_lock_active = !caps_lock_active;
        return true;
    }
    return false;
}

static char decode_scancode_to_ascii(uint8_t scancode) {
    if (scancode & 0x80) {
        handle_modifier_scancode(scancode);
        return 0;
    }
    if (handle_modifier_scancode(scancode)) {
        return 0;
    }
    bool use_upper = shift_pressed ^ caps_lock_active;
    const char *selected_table = use_upper ? scancode_ascii_shifted : scancode_ascii_normal;
    if (scancode >= 128) {
        return 0;
    }
    return selected_table[scancode];
}

static void enqueue_character(char character_code) {
    spinlock_acquire(&keyboard_lock);
    size_t next_head = (ring_buffer_head + 1) % KEYBOARD_BUFFER_CAPACITY;
    if (next_head != ring_buffer_tail) {
        keyboard_ring_buffer[ring_buffer_head] = character_code;
        ring_buffer_head = next_head;
    }
    spinlock_release(&keyboard_lock);
}

static void keyboard_interrupt_handler(const interrupt_frame_t *frame) {
    (void)frame;
    uint8_t scancode = port_byte_in(PS2_DATA_PORT);
    char decoded_character = decode_scancode_to_ascii(scancode);
    if (decoded_character != 0) {
        enqueue_character(decoded_character);
    }
    pic_send_end_of_interrupt(1);
}

void keyboard_initialize(void) {
    idt_register_handler(PIC_REMAP_OFFSET_MASTER + 1, keyboard_interrupt_handler);
    pic_unmask_irq(1);
    kprintf("[OK] Keyboard: PS/2 controller initialized on IRQ1\n");
}

bool keyboard_has_char(void) {
    return ring_buffer_head != ring_buffer_tail;
}

bool keyboard_is_ctrl_pressed(void) {
    return ctrl_pressed;
}

char keyboard_getchar(void) {
    while (!keyboard_has_char()) {
        sleep_ms(10);
    }
    spinlock_acquire(&keyboard_lock);
    char character = keyboard_ring_buffer[ring_buffer_tail];
    ring_buffer_tail = (ring_buffer_tail + 1) % KEYBOARD_BUFFER_CAPACITY;
    spinlock_release(&keyboard_lock);
    return character;
}

static void erase_last_character(struct line_buffer_context *context) {
    if (*context->length > 0) {
        (*context->length)--;
        context->buffer[*context->length] = '\0';
        kprintf("\b");
    }
}

static void append_character_to_line(struct line_buffer_context *context, char character) {
    if (*context->length + 1 < context->capacity) {
        context->buffer[*context->length] = character;
        (*context->length)++;
        context->buffer[*context->length] = '\0';
        kprintf("%c", character);
    }
}

static bool process_readline_char(struct line_buffer_context *context, char character) {
    if (character == '\n' || character == '\r') {
        kprintf("\n");
        return true;
    }
    if (character == '\b') {
        erase_last_character(context);
    } else if ((uint8_t)character >= 32 && (uint8_t)character < 127) {
        append_character_to_line(context, character);
    }
    return false;
}

size_t console_readline(char *output_buffer, size_t maximum_buffer_size) {
    if (output_buffer == NULL || maximum_buffer_size == 0) {
        return 0;
    }
    size_t current_length = 0;
    output_buffer[0] = '\0';

    struct line_buffer_context context;
    context.buffer = output_buffer;
    context.length = &current_length;
    context.capacity = maximum_buffer_size;

    while (true) {
        char character = keyboard_getchar();
        if (process_readline_char(&context, character)) {
            return current_length;
        }
    }
}
