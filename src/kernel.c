#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <limine.h>

#include "memmap.h"

#include "limine_reqs.h"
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

    idt_init();

    // Парсинг карты памяти — до любого использования памяти
    memmap_status_t st = memmap_init();
    if (st != MEMMAP_OK) {
        // TODO(pitmerl): вывести код ошибки st в serial / panic
        // Пока просто останавливаемся — без карты памяти работать нельзя
        hcf();
    }

    serial_print("[OK] Monolith kernel: ready\n");

    // Тест невалидной инструкцией, я честно говоря лучшебы поиграл в майнкрафт нежеле вот это всё
    // __asm__ volatile ("ud2");

    hcf();
}