#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <limine.h>

#include "limine_reqs.h"

// Функция полной остановки процессора (Halt and Catch Fire)
static void hcf(void) {
    // Отключаем прерывания (cli) и вводим процессор в вечный сон (hlt)
    __asm__ volatile ("cli");
    for (;;) {
        __asm__ volatile ("hlt");
    }
}

void kamin(void);

// ТОЧКА ВХОДА ЯДРА
void kamin(void) {
    // Проверяем, понял ли загрузчик нашу ревизию протокола
    if (LIMINE_BASE_REVISION_SUPPORTED == false) {
        hcf();
    }


    hcf();
}