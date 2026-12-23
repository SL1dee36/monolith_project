# Отладка Monolith через QEMU и GDB

## Сборка ядра на хосте

```bash
make -j$(nproc) IN_DOCKER=1 CC=gcc LD=ld iso
```

## Запуск QEMU в режиме отладки

В первом терминале:

```bash
make debug
```

QEMU запускается с остановленным процессором.
GDB server доступен по адресу 127.0.0.1:1234.

## Подключение GDB

Во втором терминале:

```bash
gdb build/bin/kernel.elf
```

Внутри GDB:

```gdb
target remote localhost:1234
hbreak kmain
continue
```

## Основные команды

| Команда | Назначение |
|---|---|
| continue | Продолжить выполнение |
| break function | Установить точку останова |
| hbreak function | Аппаратная точка останова |
| next | Следующая строка C |
| step | Войти в вызываемую функцию |
| stepi | Выполнить машинную инструкцию |
| info registers | Просмотреть регистры |
| backtrace | Просмотреть стек вызовов |
| print variable | Вывести значение переменной |
| x/16gx $rsp | Просмотреть содержимое стека |
| x/10i $rip | Просмотреть машинные инструкции |
| disassemble | Дизассемблировать функцию |
| Ctrl+C | Приостановить выполнение |
| quit | Завершить работу GDB |

## Отладка прерываний

```gdb
break pit_irq_handler
continue
info registers
backtrace
print *frame
```

## Примечание

Оптимизация -O2 может затруднять пошаговую отладку.
Некоторые переменные могут отображаться как optimized out.
