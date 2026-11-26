#ifndef MONOLITH_KERNEL_LIMINE_REQS_H
#define MONOLITH_KERNEL_LIMINE_REQS_H

#include <limine.h>
#include <stdint.h>

// Экспорт переменной ревизии протокола
// ВАЖНО: тип должен ТОЧНО совпадать с определением в limine_reqs.c
// (макрос LIMINE_BASE_REVISION создаёт uint64_t[3], но в .c мы объявили volatile).
// Если уберёшь volatile в .c — убери и здесь. Иначе линковщик может ругнуться.
extern volatile uint64_t limine_base_revision[3];

extern volatile struct limine_memmap_request memmap_request;

#endif // MONOLITH_KERNEL_LIMINE_REQS_H