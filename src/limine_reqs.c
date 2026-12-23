/**
 * @file limine_reqs.c
 * @brief Определение структур-запросов (requests) к загрузчику Limine.
 *
 * @details
 * Зачем нужен этот файл:
 *   Когда Limine загружает бинарный файл ядра (`kernel.elf`), он не передаёт аргументы
 *   `argc`/`argv`, как в обычных программах. Вместо этого протокол Limine работает через
 *   декларативные запросы: ядро размещает в специальной секции памяти структуры с
 *   магическими идентификаторами (`id`). До запуска `kmain()` загрузчик сканирует
 *   ELF-файл ядра, находит эти структуры и заполняет в каждой из них поле `.response`
 *   указателем на готовые данные (карту памяти, адрес фреймбуфера и т.д.).
 *
 * Как это работает:
 *   - Все запросы помещаются компилятором в секцию `.requests` между маркерами
 *     `LIMINE_REQUESTS_START_MARKER` (`.requests_start_marker`) и
 *     `LIMINE_REQUESTS_END_MARKER` (`.requests_end_marker`) — скрипт линковщика
 *     `linker.ld` собирает их в единый блок.
 *   - Атрибут `__attribute__((used))` запрещает компилятору и линковщику удалять эти
 *     переменные как «неиспользуемые» при оптимизации.
 *   - Квалификатор `volatile` обязателен: он запрещает компилятору кэшировать значения
 *     этих структур в регистрах или считать, что `.response` всегда `NULL`, ведь данные
 *     туда записывает внешняя программа (загрузчик Limine) ещё до старта `kmain()`.
 *
 * Словарь терминов для разработчика:
 *   - **Секция ELF (`.requests`)**: именованная область внутри исполняемого файла.
 *   - **HHDM (Higher Half Direct Map)**: область виртуальной памяти в верхней половине
 *     адресного пространства, куда Limine линейно отображает всю физическую память
 *     (доступ к физическому адресу `P` выполняется через `P + hhdm_offset`).
 *   - **Memmap (Memory Map)**: карта физической памяти от BIOS/UEFI, показывающая,
 *     какие диапазоны ОЗУ свободны, а какие заняты оборудованием или загрузчиком.
 *   - **RSDP (Root System Description Pointer)**: корневая структура таблиц ACPI,
 *     нужная для обнаружения контроллеров прерываний (APIC), таймеров и устройств.
 *   - **Framebuffer (Фреймбуфер)**: непрерывный массив пикселей в видеопамяти,
 *     позволяющий ядру рисовать графику и текст напрямую на экран.
 */

#include <stddef.h>
#include "limine_reqs.h"

// Маркер начала
__attribute__((used, section(".requests_start_marker"))) volatile LIMINE_REQUESTS_START_MARKER

    // Запрос ревизии
    __attribute__((used, section(".requests"))) volatile LIMINE_BASE_REVISION(3)

    // Запрос карты памяти Limine
    __attribute__((used, section(".requests"))) volatile struct limine_memmap_request
    limine_memmap_request = {.id = LIMINE_MEMMAP_REQUEST, .revision = 0, .response = NULL};

// Запрос смещения Higher Half Direct Map (HHDM)
__attribute__((used,
               section(".requests"))) volatile struct limine_hhdm_request limine_hhdm_request = {
    .id = LIMINE_HHDM_REQUEST, .revision = 0, .response = NULL};

// Запрос RSDP для поиска таблиц ACPI
__attribute__((used,
               section(".requests"))) volatile struct limine_rsdp_request limine_rsdp_request = {
    .id = LIMINE_RSDP_REQUEST, .revision = 0, .response = NULL};

// Запрос framebuffer.
__attribute__((
    used,
    section(".requests"))) volatile struct limine_framebuffer_request limine_framebuffer_request = {
    .id = LIMINE_FRAMEBUFFER_REQUEST, .revision = 0, .response = NULL};

// Маркер конца
__attribute__((used, section(".requests_end_marker"))) volatile LIMINE_REQUESTS_END_MARKER
