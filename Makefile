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

# Флаги для эмулятора QEMU:
# -M q35: современная архитектура чипсета PCIe
# -m 2G: выделяем 2 ГБ оперативной памяти
# -serial stdio: перенаправляем вывод порта COM1 прямо в наш терминал
# -no-reboot -no-shutdown: при тройном сбое (Triple Fault) не перезагружать и не закрывать окно, чтобы увидеть ошибку
QEMUFLAGS = -M q35 -m 2G -serial stdio -no-reboot -no-shutdown


ifeq ($(IN_DOCKER),0)
# ==============================================================================
# ХОСТ-МАШИНА (управление Docker-контейнером и запуск эмулятора QEMU)
# ==============================================================================

.DEFAULT_GOAL := all

# Цели, требующие кросс-компилятора — пробрасываем их внутрь Docker-контейнера
IN_CONTAINER_GOALS := kernel iso

.PHONY: all $(IN_CONTAINER_GOALS) run_only run run_iso clean distclean

# Цель по умолчанию: собрать образ и сразу запустить в QEMU
all: run

# 1. Запуск ядра в QEMU (с предварительной сборкой ISO)
run: iso
	qemu-system-x86_64 -cdrom $(IMAGE_ISO) $(QEMUFLAGS)

# Запуск ISO (синоним для run)
run_iso: run

# Запуск уже собранного ранее ISO без перекомпиляции
run_only:
	@if [ ! -f $(IMAGE_ISO) ]; then \
	    echo ">>> Ошибка: $(IMAGE_ISO) не найден. Сначала выполните 'make iso'."; \
	    exit 1; \
	fi
	qemu-system-x86_64 -cdrom $(IMAGE_ISO) $(QEMUFLAGS)

# Проброс сборочных целей внутрь Docker-контейнера
$(IN_CONTAINER_GOALS):
	@docker run --rm \
	    -v "$$(pwd):/workdir:z" \
	    -w /workdir \
	    -u "$$(id -u):$$(id -g)" \
	    -e HOME=/tmp \
	    -e IN_DOCKER=1 \
	    $(DOCKER_IMAGE) \
	    make -j$$(nproc) $@

# Очистка скомпилированных объектных файлов и каталога build/
clean:
	@echo "==> Очистка директории сборки..."
	rm -rf build/

# Полная очистка, включая удаление файлов загрузчика Limine
distclean: clean
	@echo "==> Удаление внешних зависимостей..."
	rm -rf external/limine

else
# ==============================================================================
# DOCKER-КОНТЕЙНЕР (непосредственная компиляция и сборка ISO)
# ==============================================================================

# Поиск исходников Си в корне src/ и в подпапках модулей (src/<модуль>/)
C_SRCS   = $(wildcard src/*.c src/*/*.c)
# Поиск файлов ассемблера: поддерживаем и заглавные .S, и строчные .s
ASM_SRCS = $(wildcard src/*.S src/*/*.S src/*.s src/*/*.s)

# Генерируем пути к объектным файлам для Си и для Ассемблера
OBJS = $(patsubst src/%.c, $(OBJ_DIR)/%.o, $(C_SRCS)) \
       $(patsubst src/%.S, $(OBJ_DIR)/%.s.o, $(patsubst src/%.s, $(OBJ_DIR)/%.s.o, $(ASM_SRCS)))

CC = x86_64-elf-gcc
LD = x86_64-elf-ld

# Флаги строгого контроля качества кода (предупреждения компилятора)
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
# -ffreestanding: режим без системного рантайма и стандартной библиотеки libc
# -fno-stack-protector / -fno-stack-check: отключаем проверки канареек стека
# -fno-pie / -fno-pic -mcmodel=kernel: абсолютная адресация памяти для Higher Half ядра
# -mno-red-zone: запрет 128-байтной зоны под RSP (критично для обработчиков прерываний)
# -mno-mmx -mno-sse -mno-sse2: запрет векторных инструкций в ядре без сохранения FPU контекста
# -Iinclude -I$(LIMINE_DIR): пути к нашим заголовкам и к limine.h
CFLAGS = $(WARNFLAGS) -std=c11 -O2 -g \
         -ffreestanding -fno-stack-protector -fno-stack-check \
         -fno-lto -fno-pie -fno-pic -m64 \
         -march=x86-64 -mcmodel=kernel -mno-red-zone -mno-mmx -mno-sse -mno-sse2 \
         -Iinclude -I$(LIMINE_DIR)

# Флаги компоновщика:
# -nostdlib -static: не подключаем стандартные библиотеки, статическая линковка
# -z max-page-size=0x1000: выравнивание сегментов по размеру страницы памяти (4 КБ)
# -T config/linker.ld: наш скрипт разметки памяти ядра
LDFLAGS = -nostdlib -static -m elf_x86_64 -z max-page-size=0x1000 -T config/linker.ld

.PHONY: all kernel iso clean distclean

# Цель по умолчанию внутри контейнера — собрать ISO-образ
all: iso

# Сборка только исполняемого бинарника ядра (kernel.elf)
kernel: $(KERNEL_ELF)

# Сборка загрузочного ISO-образа
iso: $(IMAGE_ISO)

# Сборка ISO: упаковка ядра и файлов загрузчика Limine
$(IMAGE_ISO): $(KERNEL_ELF) config/limine.conf | $(LIMINE_BIN)
	@echo "==> Подготовка файлов диска..."
	@rm -rf $(ISO_ROOT)
	@mkdir -p $(ISO_ROOT)/boot/limine

	# Копируем ядро и конфигурационный файл
	@cp $(KERNEL_ELF) $(ISO_ROOT)/boot/kernel.elf
	@cp config/limine.conf $(ISO_ROOT)/boot/limine/limine.conf

	# Копируем системные стадии загрузки Limine (BIOS + UEFI)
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

# Линковка: объединение объектных файлов ядра в kernel.elf
$(KERNEL_ELF): $(OBJS) config/linker.ld
	@mkdir -p $(BIN_DIR)
	@echo "==> Линковка ядра: $@"
	$(LD) $(LDFLAGS) $(OBJS) -o $@

# Компиляция C-файлов ядра в объектные .o файлы
# Символ '| $(LIMINE_BIN)' — order-only prerequisite:
# Make сначала скачает и подготовит Limine, а только потом вызовет gcc
$(OBJ_DIR)/%.o: src/%.c | $(LIMINE_BIN)
	@mkdir -p $(dir $@)
	@echo "==> Компиляция: $<"
	$(CC) $(CFLAGS) -c $< -o $@

# Универсальное правило ассемблирования для файлов .S и .s
$(OBJ_DIR)/%.s.o: src/%.S | $(LIMINE_BIN)
	@mkdir -p $(dir $@)
	@echo "==> Ассемблирование: $<"
	$(CC) $(CFLAGS) -c $< -o $@

$(OBJ_DIR)/%.s.o: src/%.s | $(LIMINE_BIN)
	@mkdir -p $(dir $@)
	@echo "==> Ассемблирование: $<"
	$(CC) $(CFLAGS) -c $< -o $@

# Загрузка и компиляция утилит загрузчика Limine
$(LIMINE_BIN):
	@if [ ! -d "$(LIMINE_DIR)" ]; then \
		echo "==> Клонирование Limine ($(LIMINE_BRANCH))..."; \
		mkdir -p external; \
		git clone https://github.com/limine-bootloader/limine.git --branch=$(LIMINE_BRANCH) --depth=1 $(LIMINE_DIR); \
	fi
	@echo "==> Сборка утилиты Limine..."
	$(MAKE) -C $(LIMINE_DIR)

clean:
	@echo "==> Очистка директории сборки..."
	rm -rf build/

distclean: clean
	@echo "==> Удаление внешних зависимостей..."
	rm -rf external/limine

endif


