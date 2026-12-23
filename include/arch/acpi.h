/**
 * @file acpi.h
 * @brief Интерфейс подсистемы ACPI: структуры таблиц, коды ошибок и публичное API поиска.
 *
 * @details
 * Зачем нужен этот файл:
 *   В современных x86-64 системах конфигурация «железа» (сколько ядер у процессора, где
 *   находятся контроллеры прерываний APIC, на каких портах висят таймеры питания и как
 *   переназначены линии прерываний) не зашита жёстко в стандарте — прошивка BIOS/UEFI
 *   передаёт её ядру в виде набора бинарных таблиц стандарта **ACPI** (Advanced
 *   Configuration and Power Interface).
 *
 * Как это работает:
 *   1. От загрузчика Limine ядро получает указатель на корневую структуру **RSDP**.
 *   2. RSDP указывает на главную таблицу-каталог: **RSDT** (32-битные адреса, ACPI v1)
 *      или **XSDT** (64-битные адреса, ACPI v2+).
 *   3. Внутри RSDT/XSDT хранится список физических адресов всех остальных таблиц, каждая
 *      из которых начинается со стандартного 36-байтного заголовка `acpi_sdt_header_t` и
 *      опознаётся по 4-символьной сигнатуре:
 *      - `"APIC"` (**MADT**) — описывает контроллеры прерываний (Local APIC, I/O APIC) и
 *        переназначения линий IRQ (**ISO** — Interrupt Source Override).
 *      - `"FACP"` (**FADT**) — содержит параметры управления питанием и адрес таймера ACPI PM.
 *
 * Словарь терминов для разработчика:
 *   - **ACPI**: промышленный стандарт описания аппаратной конфигурации и управления питанием.
 *   - **RSDP / RSDT / XSDT**: указатель (Root System Description Pointer) и корневые таблицы
 *     (Root/Extended System Description Table), образующие «оглавление» всех таблиц ACPI.
 *   - **MADT (Multiple APIC Description Table)**: таблица, описывающая архитектуру
 *     прерываний многоядерной системы (Local APIC в каждом ядре и внешний I/O APIC).
 *   - **GSI (Global System Interrupt)**: глобальный номер прерывания в системе I/O APIC.
 *   - **ISO (Interrupt Source Override)**: запись в MADT, сообщающая, что старый номер IRQ
 *     шины ISA (например, таймер IRQ 0) на самом деле подключён к другому GSI (часто GSI 2).
 *   - **`__attribute__((packed))`**: атрибут компилятора, запрещающий вставлять байты
 *     выравнивания (padding) между полями структуры, чтобы её раскладка в памяти точно
 *     совпадала с бинарным форматом таблиц прошивки.
 */
#ifndef MONOLITH_ARCH_ACPI_H
#define MONOLITH_ARCH_ACPI_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ACPI_RSDP_SIGNATURE "RSD PTR "
#define ACPI_RSDP_V1_SIZE 20U
#define ACPI_RSDP_V2_SIZE 36U
#define ACPI_RSDP_MAX_LENGTH 4096U
#define ACPI_SDT_HEADER_SIZE 36U
#define ACPI_TABLE_MAX_LENGTH (16U * 1024U * 1024U)
#define ACPI_TABLE_SIGNATURE_LENGTH 4U

#define ACPI_MADT_SIGNATURE "APIC"
#define ACPI_FADT_SIGNATURE "FACP"

#define ACPI_MAX_IOAPICS 8U
#define ACPI_MAX_ISOS 16U

#define ACPI_MADT_ENTRY_LAPIC 0U
#define ACPI_MADT_ENTRY_IOAPIC 1U
#define ACPI_MADT_ENTRY_ISO 2U
#define ACPI_MADT_ENTRY_LAPIC_OVERRIDE 5U

/** @brief Статус инициализации ACPI. */
typedef enum {
    ACPI_OK = 0,
    ACPI_NOT_INITIALIZED,
    ACPI_ERR_NO_MEMMAP,
    ACPI_ERR_NO_RSDP,
    ACPI_ERR_BAD_RSDP,
    ACPI_ERR_BAD_CHECKSUM,
    ACPI_ERR_NO_ROOT_TABLE,
    ACPI_ERR_INVALID_TABLE,
    ACPI_ERR_NO_VMM,
    ACPI_ERR_NO_MADT,
    ACPI_ERR_NO_FADT,
    ACPI_ERR_BAD_MADT,
    ACPI_ERR_BAD_FADT
} acpi_status_t;

/**
 * @brief Заголовок таблицы ACPI (SDT).
 */
typedef struct {
    char signature[ACPI_TABLE_SIGNATURE_LENGTH];
    uint32_t length;
    uint8_t revision;
    uint8_t checksum;
    char oem_id[6];
    char oem_table_id[8];
    uint32_t oem_revision;
    uint32_t creator_id;
    uint32_t creator_revision;
} __attribute__((packed)) acpi_sdt_header_t;

/**
 * @brief Структура RSDP версий 1 и 2.
 *
 * Поля после rsdt_address относятся только к версии 2. Перед обращением
 * к ним надо проверять revision.
 */
typedef struct {
    char signature[8];
    uint8_t checksum;
    char oem_id[6];
    uint8_t revision;
    uint32_t rsdt_address;
    uint32_t length;
    uint64_t xsdt_address;
    uint8_t extended_checksum;
    uint8_t reserved[3];
} __attribute__((packed)) acpi_rsdp_t;

/** @brief Заголовок таблицы MADT. */
typedef struct {
    acpi_sdt_header_t header;
    uint32_t lapic_address;
    uint32_t flags;
} __attribute__((packed)) acpi_madt_t;

/** @brief Общий заголовок записи MADT. */
typedef struct {
    uint8_t type;
    uint8_t length;
} __attribute__((packed)) acpi_madt_entry_header_t;

/** @brief Запись MADT для Local APIC. */
typedef struct {
    acpi_madt_entry_header_t entry;
    uint8_t acpi_processor_id;
    uint8_t lapic_id;
    uint32_t flags;
} __attribute__((packed)) acpi_madt_lapic_t;

/** @brief Запись MADT для I/O APIC. */
typedef struct {
    acpi_madt_entry_header_t entry;
    uint8_t ioapic_id;
    uint8_t reserved;
    uint32_t address;
    uint32_t gsi_base;
} __attribute__((packed)) acpi_madt_ioapic_t;

/** @brief Запись MADT Interrupt Source Override. */
typedef struct {
    acpi_madt_entry_header_t entry;
    uint8_t bus;
    uint8_t source_irq;
    uint32_t gsi;
    uint16_t flags;
} __attribute__((packed)) acpi_madt_iso_t;

/** @brief Запись MADT LAPIC Address Override. */
typedef struct {
    acpi_madt_entry_header_t entry;
    uint16_t reserved;
    uint64_t address;
} __attribute__((packed)) acpi_madt_lapic_override_t;

/** @brief Начальная часть таблицы FADT. */
typedef struct {
    acpi_sdt_header_t header;
    uint32_t firmware_ctrl;
    uint32_t dsdt;
    uint8_t reserved;
    uint8_t preferred_pm_profile;
    uint16_t sci_interrupt;
    uint32_t smi_cmd;
    uint8_t acpi_enable;
    uint8_t acpi_disable;
    uint8_t s4bios_req;
    uint8_t pstate_cnt;
    uint32_t pm1a_evt_blk;
    uint32_t pm1b_evt_blk;
    uint32_t pm1a_cnt_blk;
    uint32_t pm1b_cnt_blk;
    uint32_t pm2_cnt_blk;
    uint32_t pm_tmr_blk;
    uint32_t gpe0_blk;
    uint8_t gpe0_blk_len;
} __attribute__((packed)) acpi_fadt_t;

/** @brief Описание платформы, извлечённое из MADT и FADT. */
typedef struct {
    uint64_t lapic_phys;
    uint16_t sci_interrupt;
    uint32_t pm_timer_phys;
    uint8_t acpi_revision;
    uint32_t lapic_flags;
    uint8_t lapic_id;
    uint16_t lapic_count;
    acpi_madt_ioapic_t ioapics[ACPI_MAX_IOAPICS];
    size_t ioapic_count;
    acpi_madt_iso_t isos[ACPI_MAX_ISOS];
    size_t iso_count;
} acpi_platform_t;

/**
 * @brief Инициализирует ACPI и находит корневую таблицу.
 *
 * Повторный вызов после успешной инициализации возвращает ACPI_OK.
 * При ошибке состояние можно исправить и вызвать функцию повторно.
 */
acpi_status_t acpi_init(void);

/** @brief Возвращает текущий статус ACPI. */
acpi_status_t acpi_get_status(void);

/** @brief Возвращает указатель на RSDP или NULL. */
const acpi_rsdp_t *acpi_get_rsdp(void);

/** @brief Возвращает разобранные сведения платформы или NULL. */
const acpi_platform_t *acpi_get_platform(void);

/**
 * @brief Ищет таблицу ACPI по сигнатуре.
 *
 * Проверяет длину и контрольную сумму найденной таблицы.
 *
 * @param signature Четырёхбайтная сигнатура.
 * @return Заголовок таблицы или NULL.
 */
const acpi_sdt_header_t *acpi_find_table(const char *signature);

/** @brief Возвращает количество записей в корневой таблице RSDT/XSDT. */
size_t acpi_get_table_count(void);

/** @brief Выводит краткую сводку ACPI в последовательный порт. */
void acpi_print_summary(void);

#ifdef MONOLITH_HOST_TEST
/** @brief Сбрасывает состояние модуля для изолированных host-тестов. */
void acpi_test_reset(void);
#endif

#endif /* MONOLITH_ARCH_ACPI_H */
