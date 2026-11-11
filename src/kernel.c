#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <limine.h>

#include "limine_reqs.h"
#include "gdt/gdt.h"
#include "idt/idt.h"

// Функция полной остановки процессора (Halt and Catch Fire)
static void hcf(void) {
    // Отключаем прерывания (cli) и вводим процессор в вечный сон (hlt)
    __asm__ volatile ("cli");
    for (;;) {
        __asm__ volatile ("hlt");
    }
}

void kmain(void);

// ТОЧКА ВХОДА ЯДРА
void kmain(void) {
    // Проверяем, понял ли загрузчик нашу ревизию протокола
    if (LIMINE_BASE_REVISION_SUPPORTED == false) {
        hcf();
    }

    // Сначала своя GDT: IDT ссылается на её селектор кода (0x08),
    // и исключение до перехода на нашу таблицу попало бы в чужой сегмент.
    gdt_init();
    idt_init();
    serial_print("[OK] Monolith kernel: ready\n");
    
    // Тест невалидной инструкцией, я честно говоря лучшебы поиграл в майнкрафт нежеле вот это всё
    // __asm__ volatile ("ud2");

    hcf();
}

