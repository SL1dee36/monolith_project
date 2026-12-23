<img width="1194" height="299" alt="Frame 1" src="https://github.com/user-attachments/assets/e79c013f-dbf7-4e5f-ac38-6490f15a22f9" />


# Monolith Kernel


[Ссылка на доску](https://www.figma.com/board/ZalyvC9HoUxTvXOTYur1XN/%D0%AF%D0%B4%D1%80%D0%BE?node-id=0-1&t=hGzdlCd0FHKQjYbx-0)

## Структура репозитория

```text
monolith_project/
├── .github/workflows/
│   └── ci.yml                 # Конвейер CI/CD (стиль, тесты, Doxygen, сборка и QEMU)
│
├── config/                    # Файлы конфигурации
│   ├── limine.conf            # Конфигурационный файл загрузчика Limine
│   └── linker.ld              # Скрипт компоновщика (higher-half ELF)
│
├── docs/                      # Документация проекта
│   ├── manual/index.html      # HTML-справочник по ядру
│   ├── idt.md                 # Описание таблицы прерываний IDT
│   └── style_guide.md         # Руководство по стилю кода
│
├── include/                   # Публичные заголовочные файлы ядра
│   ├── arch/                  # ACPI и порты ввода-вывода (acpi.h, io.h)
│   ├── devices/               # Устройства и отладка (kprintf.h, rdtsc.h, serial.h)
│   ├── drivers/               # Драйверы (framebuffer.h, keyboard.h, pit.h, rtc.h, terminal.h)
│   ├── fonts/                 # Растровый шрифт (font8x8_basic.h)
│   ├── gdt/                   # Глобальная таблица дескрипторов (gdt.h)
│   ├── idt/                   # Прерывания и контроллер PIC (idt.h, irq.h, pic.h)
│   ├── lib/                   # Базовые библиотеки ядра (conv.h, string.h)
│   ├── mm/                    # Управление памятью (heap.h, memmap.h, pmm.h, vmm.h)
│   └── limine_reqs.h          # Запросы к загрузчику Limine
│
├── scripts/hooks/             # Git-хуки (pre-commit, commit-msg)
│
├── src/                       # Исходные файлы ядра
│   ├── arch/                  # Парсер ACPI (acpi.c)
│   ├── devices/               # kprintf.c, rdtsc.c, serial.c
│   ├── drivers/               # framebuffer.c, keyboard.c, pit.c, rtc.c, terminal.c
│   ├── gdt/                   # gdt.c, gdt.S
│   ├── idt/                   # idt.c, idt.S, irq.c, pic.c
│   ├── lib/                   # conv.c, string.c
│   ├── mm/                    # heap.c, memmap.c, pmm.c, vmm.c
│   ├── kernel.c               # Точка входа ядра (kmain)
│   └── limine_reqs.c          # Реализация запросов к загрузчику
│
├── tests/                     # Хост-тесты GoogleTest и моки (tests.mk, test_*.cpp)
├── Dockerfile                 # Сборка кросс-тулчейна x86_64-elf
├── Doxyfile                   # Конфигурация генерации документации Doxygen
├── debugging.md               # Инструкция по отладке ядра через GDB
├── Makefile                   # Скрипт сборки, запуска в QEMU и тестирования
└── README.md                  # Документация и инструкция по запуску
```

---

## Спецификация

* **Целевая архитектура:** x86_64 (64-битный режим Long Mode).
* **Загрузчик:** Limine v8.x (протокол Limine Boot Protocol v3).
* **Стандарт языка:** C11 в режиме freestanding (`-ffreestanding`, без стандартной библиотеки).

---

## Инструкция по сборке и запуску

Руководство по настройке окружения, сборке и запуску ядра **Monolith** на Linux и Windows.

### 1. Инструкция для Linux

#### Шаг 1. Установка пакетов

* **Ubuntu / Debian / Linux Mint:**
```bash
sudo apt install -y docker.io qemu-system-x86 gdb make
sudo systemctl enable --now docker
sudo usermod -aG docker $USER

```


* **Arch Linux / Manjaro:**
```bash
sudo pacman -Syu --needed docker qemu-system-x86 gdb make
sudo systemctl enable --now docker
sudo usermod -aG docker $USER

```


* **Fedora / RHEL:**
```bash
sudo dnf install -y docker-cli qemu-system-x86 gdb make
sudo systemctl enable --now docker
sudo usermod -aG docker $USER

```



#### Шаг 2. Клонирование и переход в проект

```bash
git clone https://github.com/SL1dee36/monolith_project.git
cd monolith_project

```

#### Шаг 3. Сборка и запуск

* Сборка тулчейна:
```bash
docker build -t x86_64-elf-toolchain:latest .

```

* Сборка ядра и образа ISO:
```bash
make

```


* Сборка и запуск в эмуляторе QEMU:
```bash
make run

```



---

### 2. Инструкция для Windows

**Установите [WSL2](https://learn.microsoft.com/ru-ru/windows/wsl/install) и Ubuntu** (в PowerShell от администратора):
```powershell
wsl --install -d Ubuntu

```

**Запустите wsl2**
```powershell
wsl

```

**Далее все шаги аналогичны Linux**







---

### 3. Команды сборщика (Makefile)

| Команда | Описание действия |
| --- | --- |
| `make` (или `make iso`) | Компиляция исходников и сборка загрузочного диска `build/bin/myos.iso`. |
| `make run` | Полная сборка ISO и запуск виртуальной машины в QEMU. |
| `make clean` | Очистка скомпилированных объектных файлов и каталога `build/`. |
| `make distclean` | Полная очистка, включая удаление файлов загрузчика `external/limine/`. |

---

### 4. Регламент разработки и стандарты кода

#### Работа с Git

1. Разработка любой задачи ведется в отдельной ветке. Имя ветки должно отражать суть изменений (например, `feat/serial-port` или `fix/linker-script`).
2. Прямые коммиты в ветку `main` запрещены. Вся кодовая база обновляется исключительно через Pull Request.
3. Сообщения коммитов оформляются по соглашению: тип задачи и краткое описание (например, `Refactor: pixel drawing helper` или `Fix(mem): correct page boundary`).
4. Перед созданием Pull Request автор обязан выполнить чистую сборку (`make clean && make`) и убедиться в отсутствии предупреждений компилятора.
5. Для активации локальных проверок (Git Hooks) после клонирования репозитория необходимо выполнить следующую команду:
   `git config core.hooksPath scripts/hooks`

#### Требования к коду

1. Директива `#pragma once` запрещена из-за отсутствия в стандарте ISO C — используйте стандартные include guards формата `MONOLITH_<НАЗВАНИЕ_МОДУЛЯ>_<ИМЯ_ФАЙЛА>_H`.
2. Каждый новый компонент ядра изолируется в собственных директориях `src/<модуль>/` для реализации и `include/<модуль>/` для публичных интерфейсов. Запрещено складывать файлы разных подсистем в корень `src/`.
3. Подробное руководство по стилю кодирования (комментарии, проверка типов и входных данных, безопасность прерываний, правила рефакторинга) приведено в [docs/style_guide.md](docs/style_guide.md).
