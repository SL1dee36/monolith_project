#ifndef MONOLITH_LOCATOR_SERVICE_LOCATOR_H
#define MONOLITH_LOCATOR_SERVICE_LOCATOR_H

#include <stdint.h>
#include <stdbool.h>

// Максимальное количество одновременно зарегистрированных сервисов
#define MAX_SERVICES 32
// Максимальная длина имени сервиса
#define SERVICE_NAME_MAX 32

// Тип функции для инициализации сервиса (если требуется ленивая инициализация)
typedef void* (*service_init_fn)(void);

// Запись в реестре
typedef struct {
    char name[SERVICE_NAME_MAX];
    void* instance;          // Указатель на структуру с функциями (интерфейс)
    bool is_initialized;
} service_entry_t;

// Инициализация локатора (вызывается один раз в kmain)
void locator_init(void);

// Регистрация готового экземпляра сервиса
// Возвращает true при успехе
bool locator_register(const char* name, void* instance);

// Получение сервиса по имени. Возвращает NULL, если не найден.
void* locator_get(const char* name);

#endif // MONOLITH_LOCATOR_SERVICE_LOCATOR_H