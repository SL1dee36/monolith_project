/**
 * @file limine_reqs.h
 * @brief Внешние объявления (`extern`) структур-запросов к загрузчику Limine.
 *
 * @details
 * Зачем нужен этот файл:
 *   Сами структуры запросов определяются один раз в `src/limine_reqs.c`. Этот заголовок
 *   предоставляет другим модулям ядра (`kernel.c`, `memmap.c`, `acpi.c`, `framebuffer.c`)
 *   доступ к заполненным загрузчиком ответам (`.response`).
 *
 * Словарь терминов для разработчика:
 *   - **`extern volatile`**: указывает компилятору, что переменная определена в другом
 *     файле и её содержимое может быть изменено извне (загрузчиком Limine до старта ядра),
 *     поэтому читать её нужно всегда напрямую из памяти.
 *   - **HHDM / RSDP / Memmap / Framebuffer**: см. подробную расшифровку в `src/limine_reqs.c`.
 */

#ifndef MONOLITH_KERNAL_LIMINE_REQS_H
#define MONOLITH_KERNAL_LIMINE_REQS_H

#include <limine.h>
#include <stdint.h>

// Экспорт переменной ревизии протокола
extern volatile uint64_t limine_base_revision[3];

// Запросы карты памяти, HHDM и framebuffer
extern volatile struct limine_memmap_request limine_memmap_request;
extern volatile struct limine_hhdm_request limine_hhdm_request;

extern volatile struct limine_rsdp_request limine_rsdp_request;

extern volatile struct limine_framebuffer_request limine_framebuffer_request;

#endif // MONOLITH_KERNAL_LIMINE_REQS_H
