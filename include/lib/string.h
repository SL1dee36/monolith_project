#ifndef MONOLITH_LIB_STRING_H
#define MONOLITH_LIB_STRING_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

void *memset(void *destination, int fill_byte, size_t byte_count);
void *memcpy(void *destination, const void *source, size_t byte_count);
void *memmove(void *destination, const void *source, size_t byte_count);
int memcmp(const void *first_block, const void *second_block, size_t byte_count);

size_t strlen(const char *string);
int strcmp(const char *first_string, const char *second_string);
int strncmp(const char *first_string, const char *second_string, size_t maximum_count);
char *strcpy(char *destination, const char *source);
char *strncpy(char *destination, const char *source, size_t maximum_count);

#endif /* MONOLITH_LIB_STRING_H */
