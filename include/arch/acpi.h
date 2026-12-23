/**
 * @file acpi.h
 * @brief Базовый разбор ACPI: RSDP, RSDT/XSDT и поиск таблиц.
 *
 * Модуль проверяет контрольные суммы RSDP и корневой таблицы, определяет
 * RSDT или XSDT и ищет таблицы по четырёхбайтной сигнатуре. Разбор
 * MADT и FADT выполняется в следующем слое.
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
    ACPI_ERR_NO_VMM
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
