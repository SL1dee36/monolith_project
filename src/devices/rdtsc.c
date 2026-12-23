/**
 * @file rdtsc.c
 * @brief Реализация чтения TSC и проверки поддержки `rdtscp` через `cpuid`.
 *
 * @details
 * Зачем нужен этот файл:
 *   Выполняет ассемблерные инструкции `rdtsc`, `rdtscp` и `cpuid` для получения
 *   счётчика тактов процессора и проверки возможностей CPU.
 *
 * Как это работает:
 *   - Инструкция `rdtsc` возвращает 64-битный результат в паре 32-битных регистров
 *     `EDX:EAX` (старшие 32 бита в `EDX`, младшие в `EAX`), которые склеиваются в `uint64_t`.
 *   - `rdtscp_is_supported()` сначала вызывает `cpuid` с `EAX = 0x80000000`, чтобы узнать
 *     максимальный поддерживаемый расширенный лист `cpuid`, затем с `EAX = 0x80000001`
 *     и проверяет 27-й бит регистра `EDX` (флаг `RDTSCP`).
 *   - `rdtscp()` дополнительно возвращает содержимое регистра `ECX` (`IA32_TSC_AUX`).
 *
 * Словарь терминов для разработчика:
 *   - **`cpuid`**: инструкция x86 для запроса информации о модели и возможностях процессора.
 *   - **`EDX:EAX`**: классическое соглашение x86, при котором 64-битное число возвращается
 *     в двух 32-битных регистрах (`((uint64_t)hi << 32) | lo`).
 */

#include "devices/rdtsc.h"

#include <stddef.h>

uint64_t rdtsc(void) {
    uint32_t lo;
    uint32_t hi;

    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));

    return ((uint64_t)hi << 32) | lo;
}

bool rdtscp_is_supported(void) {
    uint32_t eax = 0x80000000u;
    uint32_t ebx;
    uint32_t ecx = 0;
    uint32_t edx;

    __asm__ volatile("cpuid" : "+a"(eax), "=b"(ebx), "+c"(ecx), "=d"(edx));

    if (eax < 0x80000001u) {
        return false;
    }

    eax = 0x80000001u;
    ecx = 0;

    __asm__ volatile("cpuid" : "+a"(eax), "=b"(ebx), "+c"(ecx), "=d"(edx));

    return (edx & (1u << 27)) != 0;
}

uint64_t rdtscp(uint32_t *aux) {
    uint32_t lo;
    uint32_t hi;
    uint32_t cpu_aux;

    __asm__ volatile("rdtscp" : "=a"(lo), "=d"(hi), "=c"(cpu_aux) : : "memory");

    if (aux != NULL) {
        *aux = cpu_aux;
    }

    return ((uint64_t)hi << 32) | lo;
}
