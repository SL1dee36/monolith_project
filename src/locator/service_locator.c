#include "locator/service_locator.h"
#include <string.h> // В freestanding-окружении потребуется своя реализация strcmp/strncpy

static service_entry_t services[MAX_SERVICES];
static int service_count = 0;

void locator_init(void) {
    service_count = 0;
    // Можно добавить memset, если есть реализация
}

bool locator_register(const char* name, void* instance) {
    if (service_count >= MAX_SERVICES || name == NULL || instance == NULL) {
        return false;
    }
    // Проверка на дубликат (простая)
    for (int i = 0; i < service_count; i++) {
        // strcmp должен быть доступен или реализован
        if (strcmp(services[i].name, name) == 0) {
            return false; // Уже зарегистрирован
        }
    }
    // Копируем имя (нужна своя strncpy)
    strncpy(services[service_count].name, name, SERVICE_NAME_MAX - 1);
    services[service_count].name[SERVICE_NAME_MAX - 1] = '\0';
    services[service_count].instance = instance;
    services[service_count].is_initialized = true;
    service_count++;
    return true;
}

void* locator_get(const char* name) {
    for (int i = 0; i < service_count; i++) {
        if (strcmp(services[i].name, name) == 0) {
            return services[i].instance;
        }
    }
    return NULL;
}