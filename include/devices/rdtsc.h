#include <stdint.h>

/**
 * @brief
 *  Функция возращает число такта процессора с регистров EDX:EAX в виде 64битного числа
 *
 * @param void
 *
 * @return
 *  Число тактов процессора
 */
inline uint64_t rdtsc(void);

