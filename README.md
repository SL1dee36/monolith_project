# Monolith Kernel

[Ссылка на доску](https://figma.com)

## Структура репозитория

```text
monolith_project/
├── config/                # Файлы конфигурации
│   ├── limine.conf        # Конфигурационный файл загрузчика Limine
│   └── linker.ld          # Скрипт компоновщика
│
├── include/               # Публичные заголовочные файлы ядра
│   └── limine_reqs.h      # Запросы к загрузчику Limine
│
├── Makefile               # Скрипт сборки проекта
├── README.md              # Документация и инструкция по запуску
│
└── src/                   # Исходные файлы ядра
    ├── kernel.c           # Точка входа ядра (kmain)
    └── limine_reqs.c      # Реализация запросов к загрузчику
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
sudo usermod -aG docker \$USER
```

* **Arch Linux / Manjaro:**
```bash
sudo pacman -Syu --needed docker qemu-system-x86 gdb make
sudo systemctl enable --now docker
sudo usermod -aG docker \$USER
```

* **Fedora / RHEL:**
```bash
sudo dnf install -y docker-cli qemu-system-x86 gdb make
sudo systemctl enable --now docker
sudo usermod -aG docker \$USER
```

#### Шаг 2. Клонирование и переход в проект

```bash
git clone https://github.com
cd monolith_project
```

#### Шаг 3. Сборка и запуск

* Сборка тулчейна:
```bash
docker build -t x86_64-elf-toolchain:latest .
```

* Сборка ядра и образа ISO (без запуска):
```bash
make iso
```

* Сборка и запуск в эмуляторе QEMU:
```bash
make
# или
make run
```

---

### 2. Инструкция для Windows

**Установите [WSL2](https://microsoft.com) и Ubuntu** (в PowerShell от администратора):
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

#### Вариант А. Сборка через Docker (рекомендуется для чистой среды)

* Сборка тулчейна:
```bash
docker build -t x86_64-elf-toolchain:latest .
```

* Сборка ядра и образа ISO (без запуска):
```bash
make iso
```

* Сборка и запуск в эмуляторе QEMU:
```bash
make
# или
make run
```

#### Вариант Б. Быстрая локальная сборка без Docker (для Linux / WSL2)

Если в системе уже установлены `gcc` и `ld` (пакет `build-essential`), можно собрать проект напрямую без ожидания сборки Docker-образа:

```bash
make IN_DOCKER=1 CC=gcc LD=ld iso
make run_only
```

| Команда | Описание действия |
| --- | --- |
| `make` (или `make run`, `make run_iso`) | Полная сборка ISO-образа в контейнере и запуск виртуальной машины в QEMU. |
| `make iso` | Компиляция исходников и сборка загрузочного диска `build/bin/myos.iso` (без запуска). |
| `make kernel` | Компиляция и линковка только исполняемого файла ядра `build/bin/kernel.elf`. |
| `make run_only` | Запуск уже собранного ранее образа `build/bin/myos.iso` в QEMU без перекомпиляции. |
| `make clean` | Очистка скомпилированных объектных файлов и каталога `build/`. |
| `make distclean` | Полная очистка, включая удаление файлов загрузчика `external/limine/`. |

---

### 4. Регламент разработки и стандарты кода

#### Работа с Git

1. Разрабока любой задачи ведется в отдельной ветке. Имя ветки должно отражать суть изменений (например, `feat/serial-port` или `fix/linker-script`).
2. Прямые коммиты в ветку `main` запрещены. Вся кодовая база обновляется исключительно через Pull Request.
3. Сообщения коммитов оформляются по соглашению: тип задачи и краткое описание (например, `Refactor: pixel drawing helper` или `Fix(mem): correct page boundary`).
4. Перед созданием Pull Request автор обязан выполнить чистую сборку (`make clean && make iso`) и убедиться в отсутствии предупреждений компилятора.

#### Требования к коду

1. Директива `#pragma once` запрещена из-за отсутствия в стандарте ISO C — используйте стандартные include guards формата `MONOLITH_<НАЗВАНИЕ_МОДУЛЯ>_<ИМЯ_ФАЙЛА>_H`.
2. Каждый новый компонент ядра изолируется в собственных директориях `src/<модуль>/` для реализации и `include/<модуль>/` для публичных интерфейсов. Запрещено складывать файлы разных подсистем в корень `src/`.

