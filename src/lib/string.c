#include "lib/string.h"

void *memset(void *destination, int fill_byte, size_t byte_count) {
    uint8_t *destination_pointer = (uint8_t *)destination;
    uint8_t value_to_write = (uint8_t)fill_byte;

    for (size_t index = 0; index < byte_count; index++) {
        destination_pointer[index] = value_to_write;
    }
    return destination;
}

void *memcpy(void *destination, const void *source, size_t byte_count) {
    uint8_t *destination_pointer = (uint8_t *)destination;
    const uint8_t *source_pointer = (const uint8_t *)source;

    for (size_t index = 0; index < byte_count; index++) {
        destination_pointer[index] = source_pointer[index];
    }
    return destination;
}

void *memmove(void *destination, const void *source, size_t byte_count) {
    uint8_t *destination_pointer = (uint8_t *)destination;
    const uint8_t *source_pointer = (const uint8_t *)source;

    if (destination_pointer < source_pointer) {
        return memcpy(destination, source, byte_count);
    }
    for (size_t index = byte_count; index > 0; index--) {
        destination_pointer[index - 1] = source_pointer[index - 1];
    }
    return destination;
}

int memcmp(const void *first_block, const void *second_block, size_t byte_count) {
    const uint8_t *first_pointer = (const uint8_t *)first_block;
    const uint8_t *second_pointer = (const uint8_t *)second_block;

    for (size_t index = 0; index < byte_count; index++) {
        if (first_pointer[index] != second_pointer[index]) {
            return (int)first_pointer[index] - (int)second_pointer[index];
        }
    }
    return 0;
}

size_t strlen(const char *string) {
    size_t length = 0;
    while (string[length] != '\0') {
        length++;
    }
    return length;
}

int strcmp(const char *first_string, const char *second_string) {
    size_t index = 0;
    while (first_string[index] != '\0' && first_string[index] == second_string[index]) {
        index++;
    }
    return (int)((unsigned char)first_string[index]) - (int)((unsigned char)second_string[index]);
}

int strncmp(const char *first_string, const char *second_string, size_t maximum_count) {
    for (size_t index = 0; index < maximum_count; index++) {
        if (first_string[index] != second_string[index] || first_string[index] == '\0') {
            return (int)((unsigned char)first_string[index]) - (int)((unsigned char)second_string[index]);
        }
    }
    return 0;
}

char *strcpy(char *destination, const char *source) {
    size_t index = 0;
    while (source[index] != '\0') {
        destination[index] = source[index];
        index++;
    }
    destination[index] = '\0';
    return destination;
}

char *strncpy(char *destination, const char *source, size_t maximum_count) {
    size_t index = 0;
    while (index < maximum_count && source[index] != '\0') {
        destination[index] = source[index];
        index++;
    }
    while (index < maximum_count) {
        destination[index] = '\0';
        index++;
    }
    return destination;
}
