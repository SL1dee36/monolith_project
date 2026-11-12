# Monolith Kernel

[Ссылка на доску](https://www.figma.com/board/ZalyvC9HoUxTvXOTYur1XN/%D0%AF%D0%B4%D1%80%D0%BE?node-id=0-1&t=hGzdlCd0FHKQjYbx-0)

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
| `make kernel` | **Только компиляция ядра.** Проверяет код Си/Ассемблера на ошибки и собирает исполняемый файл `build/bin/kernel.elf`. Без создания диска и без запуска QEMU. |
| `make iso` | **Только создание ISO-образа.** Берет скомпилированное ядро и упаковывает его в загрузочный диск `build/bin/myos.iso` с помощью утилиты `xorriso`. |
| `make run_only` | **Только запуск эмулятора.** Запускает QEMU со старым, ранее собранным ISO-образом. Полностью игнорирует любые свежие изменения в исходном коде. |
| `make run` *(или `make`)* | **Полный цикл разработки.** Автоматически проверяет изменения, перекомпилирует ядро, обновляет ISO-образ и запускает виртуальную машину в QEMU. |
| `make run_iso` | **Сборка диска и запуск.** Пропускает компиляцию исходников ядра, но принудительно пересобирает ISO-диск (например, если вы изменили `limine.conf`) и открывает QEMU. |
| `make clean` | **Очистка артефактов сборки.** Полностью удаляет каталог `build/` со всеми объектными файлами, ядром и ISO-образом. |
| `make distclean` | **Глубокая очистка.** Выполняет команду `clean` и дополнительно удаляет загруженную из интернета папку загрузчика `external/limine/`. |

---

### 4. Регламент разработки и стандарты кода

#### Работа с Git

1. Разработка любой задачи ведется в отдельной ветке. Имя ветки должно отражать суть изменений (например, `feat/serial-port` или `fix/linker-script`).
2. Прямые коммиты в ветку `main` запрещены. Вся кодовая база обновляется исключительно через Pull Request.
3. Сообщения коммитов оформляются по соглашению: тип задачи и краткое описание (например, `Refactor: pixel drawing helper` или `Fix(mem): correct page boundary`).
4. Перед созданием Pull Request автор обязан выполнить чистую сборку (`make clean && make`) и убедиться в отсутствии предупреждений компилятора.

#### Требования к коду

1. Директива `#pragma once` запрещена из-за отсутствия в стандарте ISO C — используйте стандартные include guards формата `MONOLITH_<НАЗВАНИЕ_МОДУЛЯ>_<ИМЯ_ФАЙЛА>_H`.
2. Каждый новый компонент ядра изолируется в собственных директориях `src/<модуль>/` для реализации и `include/<модуль>/` для публичных интерфейсов. Запрещено складывать файлы разных подсистем в корень `src/`.
