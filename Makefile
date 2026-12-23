# ==============================================================================
# @file Makefile
# @brief Главный сценарий сборки ядра Monolith, создания ISO-образа и запуска в QEMU.
#
# Зачем нужен этот файл:
#   Сборка ядра ОС требует кросс-компилятора (`x86_64-elf-gcc`) и утилит создания
#   загрузочного ISO (`xorriso`, `limine`). Чтобы не требовать от разработчика ручной
#   сборки тулчейна на хосте, Makefile автоматически пробрасывает цели `all` и `iso`
#   внутрь Docker-контейнера `x86_64-elf-toolchain:latest` (если `IN_DOCKER=0`), а
#   цели `run` / `debug` / `test` запускает на хосте.
#
# Основные цели:
#   - `make` / `make all` — компиляция `.c` и `.S` с флагами `-ffreestanding -mno-red-zone`,
#     линковка `build/bin/kernel.elf` по скрипту `config/linker.ld` и сборка `myos.iso`.
#   - `make run` — запуск собранного ISO в эмуляторе QEMU (`-M q35 -m 2G -serial stdio`).
#   - `make debug` — запуск QEMU в режиме ожидания отладчика GDB (`-s -S` на порту 1234).
#   - `make test` — запуск host-тестов (см. `tests/tests.mk`).
#
# Словарь терминов:
#   - Кросс-компилятор (`x86_64-elf-gcc`): компилятор на машине разработчика, который
#     генерирует машинный код без привязки к хостовой ОС (Linux/Windows).
#   - `-mno-red-zone`: запрещает компилятору использовать 128 байт «красной зоны» ниже
#     `RSP`, иначе аппаратное прерывание CPU затрёт локальные переменные функции.
# ==============================================================================

IN_DOCKER ?= $(shell [ -f /.dockerenv ] && echo 1 || echo 0)

DOCKER_IMAGE = x86_64-elf-toolchain:latest

LIMINE_BRANCH = v8.x-binary
LIMINE_DIR    = external/limine
LIMINE_BIN    = $(LIMINE_DIR)/limine

OBJ_DIR  = build/obj
BIN_DIR  = build/bin
ISO_ROOT = build/iso_root

KERNEL_ELF = $(BIN_DIR)/kernel.elf
IMAGE_ISO  = $(BIN_DIR)/myos.iso

# Флаги для эмулятора QEMU
QEMUFLAGS = -M q35 -m 2G -serial stdio -no-reboot -no-shutdown



ifeq ($(IN_DOCKER),0)
# Хост

.DEFAULT_GOAL := all

# Только те цели, которым нужен тулчейн, гоняем через контейнер.
IN_CONTAINER_GOALS := all iso
.PHONY: $(IN_CONTAINER_GOALS) clean distclean run debug

$(IN_CONTAINER_GOALS):
	@docker run --rm \
	    -v "$$(pwd):/workdir:z" \
	    -w /workdir \
	    -u "$$(id -u):$$(id -g)" \
	    -e HOME=/tmp \
	    -e IN_DOCKER=1 \
	    $(DOCKER_IMAGE) \
	    make -j$$(nproc) $@


clean:
	rm -rf build/

distclean: clean
	rm -rf external/limine


# 1. Запуск ядра в QEMU
run:
	@if [ ! -f build/bin/myos.iso ]; then \
	    echo ">>> build/bin/myos.iso не найден."; \
	    exit 1; \
	fi
	qemu-system-x86_64 -cdrom $(IMAGE_ISO) $(QEMUFLAGS)

# Запуск QEMU с GDB stub.
debug:
	@if [ ! -f $(IMAGE_ISO) ]; then \
	    echo ">>> $(IMAGE_ISO) не найден."; \
	    exit 1; \
	fi
	@echo ">>> GDB server: localhost:1234"
	qemu-system-x86_64 -cdrom $(IMAGE_ISO) $(QEMUFLAGS) \
	    -S -gdb tcp:127.0.0.1:1234

else
# Контейнер


C_SRCS   = $(wildcard src/*.c src/*/*.c)
ASM_SRCS = $(wildcard src/*.S src/*/*.S)

OBJS = $(patsubst src/%.c, $(OBJ_DIR)/%.o, $(C_SRCS)) \
       $(patsubst src/%.S, $(OBJ_DIR)/%.s.o, $(ASM_SRCS))

CC = x86_64-elf-gcc
LD = x86_64-elf-ld

WARNFLAGS = -Wall -Wextra -Wpedantic \
            -Wshadow \
            -Wpointer-arith \
            -Wcast-align \
            -Wwrite-strings \
            -Wmissing-prototypes \
            -Wstrict-prototypes \
            -Wredundant-decls \
            -Wnested-externs \
            -Wundef

# Флаги компилятора:
# -ffreestanding: режим без системного рантайма и libc
# -fno-stack-protector / -fno-stack-check: отключаем проверки канареек стека
# -fno-pie / -fno-pic: абсолютная адресация памяти (Higher Half)
# -mno-red-zone: запрет 128-байтной зоны под RSP (критично для прерываний ядра)
# -Iinclude -I$(LIMINE_DIR): пути к вашим заголовкам и к limine.h
CFLAGS = $(WARNFLAGS) -std=c11 -O2 -g \
         -ffreestanding -fno-stack-protector -fno-stack-check \
         -fno-lto -fno-pie -fno-pic -m64 \
         -march=x86-64 -mcmodel=kernel -mno-red-zone -mno-mmx -mno-sse -mno-sse2 \
         -Iinclude -I$(LIMINE_DIR)

# Флаги компоновщика:
LDFLAGS = -nostdlib -static -m elf_x86_64 -z max-page-size=0x1000 -z noexecstack -T config/linker.ld



.PHONY: all iso clean distclean


# Цель по умолчанию: собрать образ и запустить в QEMU
all: iso

# 2. Создание загрузочного ISO-образа
iso: $(IMAGE_ISO)

$(IMAGE_ISO): $(KERNEL_ELF) config/limine.conf $(LIMINE_BIN)
	@echo "==> Подготовка файлов диска..."
	@rm -rf $(ISO_ROOT)
	@mkdir -p $(ISO_ROOT)/boot/limine

	# Копируем ядро и конфигурационный файл
	@cp $(KERNEL_ELF) $(ISO_ROOT)/boot/kernel.elf
	@cp config/limine.conf $(ISO_ROOT)/boot/limine/limine.conf

	# Копируем системные стадии загрузки Limine
	@cp $(LIMINE_DIR)/limine-bios.sys \
	    $(LIMINE_DIR)/limine-bios-cd.bin \
	    $(LIMINE_DIR)/limine-uefi-cd.bin $(ISO_ROOT)/boot/limine/
	
	@echo "==> Упаковка ISO через xorriso..."
	@xorriso -as mkisofs -b boot/limine/limine-bios-cd.bin \
	        -no-emul-boot -boot-load-size 4 -boot-info-table \
	        --efi-boot boot/limine/limine-uefi-cd.bin \
	        -efi-boot-part --efi-boot-image --protective-msdos-label \
	        $(ISO_ROOT) -o $(IMAGE_ISO)

	@echo "==> Разметка загрузочных секторов диска..."
	@./$(LIMINE_BIN) bios-install $(IMAGE_ISO)
	@echo "[OK] Образ готов: $(IMAGE_ISO)"


# 3. Линковка: объединение объектных файлов ядра в kernel.elf
$(KERNEL_ELF): $(OBJS) config/linker.ld
	@mkdir -p $(BIN_DIR)
	@echo "==> Линковка ядра: $@"
	$(LD) $(LDFLAGS) $(OBJS) -o $@

# 4. Компиляция C-файлов ядра в объектные .o файлы
# Символ '| $(LIMINE_BIN)' — order-only prerequisite:
# Make сначала скачает и подготовит Limine, а только потом вызовет gcc
$(OBJ_DIR)/%.o: src/%.c | $(LIMINE_BIN)
	@mkdir -p $(dir $@)
	@echo "==> Компиляция: $<"
	$(CC) $(CFLAGS) -c $< -o $@

$(OBJ_DIR)/%.s.o: src/%.S | $(LIMINE_BIN)
	@mkdir -p $(dir $@)
	@echo "==> Ассемблирование: $<"
	$(CC) $(CFLAGS) -c $< -o $@

# 5. Загрузка и компиляция инструментов Limine
$(LIMINE_BIN):
	@if [ ! -d "$(LIMINE_DIR)" ]; then \
		echo "==> Клонирование Limine ($(LIMINE_BRANCH))..."; \
		mkdir -p external; \
		git clone https://github.com/limine-bootloader/limine.git --branch=$(LIMINE_BRANCH) --depth=1 $(LIMINE_DIR); \
	fi
	@echo "==> Сборка утилиты Limine..."
	$(MAKE) -C $(LIMINE_DIR)

endif

# Host-тесты (make test). Держать в конце файла.
include tests/tests.mk
