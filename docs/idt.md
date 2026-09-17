# Таблица дескрипторов прерываний (IDT) в x86_64

## 1. Общие сведения

Таблица дескрипторов прерываний (Interrupt Descriptor Table, IDT) связывает каждый вектор прерывания (0–255) с соответствующей точкой входа в ядре (ISR — Interrupt Service Routine).

В 64-битном режиме (Long Mode) дескриптор шлюза расширен с 8 до 16 байт (128 бит), так как целевой адрес обработчика (RIP) является 64-битным.

Компоненты подсистемы IDT расположены в:
- `include/idt/idt.h` — структуры данных, константы шлюзов и API.
- `src/idt/idt.c` — таблица дескрипторов, регистрация обработчиков и диспетчеризация.
- `src/idt/idt.S` — 256 ассемблерных стабов, сохранение контекста регистров и `lidt`.

---

## 2. Структура дескриптора (Gate Descriptor)

Каждая запись в IDT занимает 16 байт (`idt_entry_t`):

| Смещение | Размер | Поле | Описание |
|:---:|:---:|:---|:---|
| `0x00` | 2 байта | `isr_low` | Биты 0..15 виртуального адреса обработчика |
| `0x02` | 2 байта | `kernel_cs` | Селектор сегмента кода в GDT (0x08) |
| `0x04` | 1 байт | `ist` | Биты 0..2: индекс в Interrupt Stack Table (TSS) |
| `0x05` | 1 байт | `type_attributes` | Флаг присутствия (P), DPL, тип шлюза |
| `0x06` | 2 байта | `isr_mid` | Биты 16..31 виртуального адреса обработчика |
| `0x08` | 4 байта | `isr_high` | Биты 32..63 виртуального адреса обработчика |
| `0x0C` | 4 байта | `reserved` | Зарезервировано процессором (0) |

### Типы шлюзов (`type_attributes`):
- `0x8E` (`IDT_GATE_INTERRUPT`) — 64-битный Interrupt Gate (P=1, DPL=0, Type=0xE). Процессор автоматически сбрасывает флаг `IF` при входе.
- `0x8F` (`IDT_GATE_TRAP`) — 64-битный Trap Gate (P=1, DPL=0, Type=0xF). Флаг `IF` не сбрасывается.
- `0xEE` (`IDT_GATE_USER`) — 64-битный Interrupt Gate кольца 3 (P=1, DPL=3, Type=0xE) для программных прерываний из пространства пользователя.

---

## 3. Регистр IDTR

Регистр IDTR загружается инструкцией `lidt` и описывается структурой `idtr_t` (10 байт):
- `limit` (uint16_t): размер IDT в байтах минус 1 (`256 * 16 - 1 = 4095` / `0x0FFF`).
- `base` (uint64_t): 64-битный виртуальный адрес базового массива `idt`.

---

## 4. Стек-фрейм прерывания (`interrupt_frame_t`)

При возникновении прерывания процессор переключает стек (при необходимости по TSS/IST) и автоматически помещает:
```text
+--------------------+
|        SS          | +40
|       RSP          | +32
|      RFLAGS        | +24
|        CS          | +16
|       RIP          | +8
|  Error Code / 0    | +0  <-- Аппаратный код ошибки (или dummy 0 от стаба)
+--------------------+
```

### Обработка Error Code
Процессор x86_64 помещает аппаратный код ошибки только для следующих исключений:
- `8` (#DF: Double Fault)
- `10` (#TS: Invalid TSS)
- `11` (#NP: Segment Not Present)
- `12` (#SS: Stack-Segment Fault)
- `13` (#GP: General Protection Fault)
- `14` (#PF: Page Fault)
- `17` (#AC: Alignment Check)
- `21` (#CP: Control Protection Exception)
- `29` (#VC: VMM Communication Exception)
- `30` (#SX: Security Exception)

Для всех остальных векторов стаб помещает фиктивный `push $0`, обеспечивая единую структуру `interrupt_frame_t`.

### Сохранение GPR
Общий диспетчер `isr_common_stub` сохраняет 15 регистров общего назначения (R15..RAX), сбрасывает `DF` инструкцией `cld` согласно System V AMD64 ABI, помещает указатель на сохраненный фрейм в `RDI` и вызывает C-функцию `isr_handler`. Возврат осуществляется через `iretq`.

---

## 5. Карта векторов

| Векторы | Назначение |
|:---:|:---|
| `0 – 31` | Исключения архитектуры x86_64 (Faults, Traps, Aborts). При отсутствии обработчика ядро останавливает CPU (`cli; hlt`). |
| `32 – 47` | Аппаратные прерывания IRQ0–IRQ15 (перенаправленный PIC 8259). |
| `48 – 255` | Пользовательские прерывания, системные вызовы и прерывания APIC. |

---

## 6. Обработчик Kernel Panic

Если для аппаратного исключения процессора (векторы 0–31) не был зарегистрирован кастомный обработчик, диспетчер `isr_handler` перенаправляет управление в `kernel_panic`:

```c
void kernel_panic(const char *message, const interrupt_frame_t *frame) __attribute__((noreturn));
```

### Выполняемые действия:
1. Глобально отключает прерывания (`cli`).
2. Выводит подробный дамп в последовательный порт COM1 (`0x3F8` / QEMU `stdio`):
   - Сообщение паники и вектор с названием исключения (например, `#DE: Divide-by-zero`, `#PF: Page Fault`, `#GP: General Protection Fault`).
   - Код ошибки (`Error Code`).
   - Регистр `CR2` (виртуальный адрес сбоя при Page Fault) и `CR3` (базовый адрес PML4).
   - `RIP`, `CS`, `RFLAGS`, `RSP`, `SS`.
   - Полный снимок регистров общего назначения: `RAX`, `RBX`, `RCX`, `RDX`, `RSI`, `RDI`, `RBP`, `R8`–`R15`.
3. Переводит процессор в бесконечный цикл останова (`for (;;) { hlt; }`).

---

## 7. Публичный API

```c
// Инициализация таблицы 256 шлюзами и загрузка IDTR
void idt_init(void);

// Установка дескриптора вектора
void idt_set_descriptor(uint8_t vector, void *isr, uint8_t flags);

// Установка дескриптора с выбором стека IST (1..7)
void idt_set_descriptor_ist(uint8_t vector, void *isr, uint8_t flags, uint8_t ist);

// Регистрация C-функции обработчика
void idt_register_handler(uint8_t vector, isr_handler_t handler);

// Загрузка IDTR через lidt
void idt_load(const idtr_t *idtr);

// Аварийный останов ядра с дампом регистров
void kernel_panic(const char *message, const interrupt_frame_t *frame) __attribute__((noreturn));

// Вывод отладочной строки в порт COM1 (0x3F8)
void serial_print(const char *str);

// Управление флагом IF
void interrupts_enable(void);      // sti
void interrupts_disable(void);     // cli
bool interrupts_are_enabled(void); // проверка бита IF в RFLAGS
```

---

## 8. Требования к сборке

Для Higher-Half размещения ядра (`0xffffffff80000000` в `config/linker.ld`) обязателен флаг компилятора:
```makefile
CFLAGS += -mcmodel=kernel -mno-red-zone
```
Без модели `kernel` компоновщик генерирует ошибку усечения 32-битных беззнаковых релокаций (`relocation truncated to fit: R_X86_64_32 against .bss`).

---

## 9. Проверка и тестирование в QEMU

Ядро выводит все логи и аварийный дамп через порт COM1 (`0x3F8`), перенаправленный в стандартный вывод терминала параметром `-serial stdio` в Makefile.

### Пример проверки сбоя в `kmain`:
```c
void kmain(void) {
    idt_init();
    serial_print("[OK] Monolith kernel: ready\n");

    // Вызов аппаратного исключения #UD (Invalid Opcode)
    __asm__ volatile ("ud2");

    hcf();
}
```

### Пример вывода при возникновении ошибки:
```text
[OK] IDT: 256 descriptors initialized
[OK] Monolith kernel: ready

======================= KERNEL PANIC =======================
Message: Invalid Opcode (#UD)
Vector:  6 (Invalid Opcode (#UD))
Error:   0x0000000000000000
CR3:     0x000000007FF5A000

RIP: 0xFFFFFFFF80000045   CS:     0x0000000000000028
RSP: 0xFFFF80007FF6AFE8   SS:     0x0000000000000030
RFLAGS: 0x0000000000010046

RAX: ...   RBX: ...   RCX: ...   RDX: ...
RSI: ...   RDI: ...   RBP: ...   R8:  ...
R9:  ...   R10: ...   R11: ...   R12: ...
R13: ...   R14: ...   R15: ...
System halted.
============================================================
```
