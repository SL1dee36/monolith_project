CC = gcc
LD = ld

LIMINE_BRANCH = v8.x-binary
LIMINE_DIR    = external/limine
LIMINE_BIN    = $(LIMINE_DIR)/limine

OBJ_DIR  = build/obj
BIN_DIR  = build/bin
ISO_ROOT = build/iso_root

KERNEL_ELF = $(BIN_DIR)/kernel.elf
IMAGE_ISO  = $(BIN_DIR)/myos.iso

C_SRCS   = $(wildcard src/*.c src/*/*.c)
ASM_SRCS = $(wildcard src/*.S src/*/*.S)

OBJS = $(patsubst src/%.c, $(OBJ_DIR)/%.o, $(C_SRCS)) \
       $(patsubst src/%.S, $(OBJ_DIR)/%.s.o, $(ASM_SRCS))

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

CFLAGS = $(WARNFLAGS) -std=c11 -O2 -g \
         -ffreestanding -fno-stack-protector -fno-stack-check \
         -fno-lto -fno-pie -fno-pic -m64 \
         -march=x86-64 -mcmodel=kernel -mno-red-zone -mno-mmx -mno-sse -mno-sse2 \
         -Iinclude -I$(LIMINE_DIR)

LDFLAGS = -nostdlib -static -m elf_x86_64 -z max-page-size=0x1000 -T config/linker.ld

QEMUFLAGS = -M q35 -m 2G -serial stdio -no-reboot -no-shutdown

.PHONY: all kernel iso run_only run run_iso clean distclean

# ==============================================================================
# ПОЛЬЗОВАТЕЛЬСКИЕ КОМАНДЫ (ИНТЕРФЕЙС)
# ==============================================================================

# Цель по умолчанию: Скомпилировать, создать iso и запустить qemu
all: run

# 1. Только скомпилировать ядро (создает kernel.elf)
kernel: $(KERNEL_ELF)

# 2. Только создать iso образ на основе скомпилированных файлов
iso: $(IMAGE_ISO)

# 3. Только запустить qemu с ранее созданным iso (без проверки изменений и пересборки)
run_only:
	qemu-system-x86_64 -cdrom $(IMAGE_ISO) $(QEMUFLAGS)

# 4. Скомпилировать, создать iso и запустить qemu (полный цикл)
run: iso
	qemu-system-x86_64 -cdrom $(IMAGE_ISO) $(QEMUFLAGS)

# 5. Создать iso и запустить qemu (без принудительной перекомпиляции ядра, если elf уже есть)
run_iso: $(IMAGE_ISO)
	qemu-system-x86_64 -cdrom $(IMAGE_ISO) $(QEMUFLAGS)

# 6. Очистить скомпилированные файлы (всю папку build)
clean:
	@echo "==> Очистка папки build..."
	rm -rf build/

# 7. Очистить все файлы, которые генерирует make (build и скачанный limine)
distclean: clean
	@echo "==> Полная очистка внешних зависимостей..."
	rm -rf external/limine


# ==============================================================================
# ВНУТРЕННИЕ ПРАВИЛА СБОРКИ
# ==============================================================================

# Правило создания ISO-образа
$(IMAGE_ISO): $(KERNEL_ELF) config/limine.conf | $(LIMINE_BIN)
	@echo "==> Подготовка файлов диска..."
	@rm -rf $(ISO_ROOT)
	@mkdir -p $(ISO_ROOT)/boot/limine
	
	@cp $(KERNEL_ELF) $(ISO_ROOT)/boot/kernel.elf
	@cp config/limine.conf $(ISO_ROOT)/boot/limine/limine.conf
	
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

# Правило линков�и ядра
$(KERNEL_ELF): $(OBJS) config/linker.ld
	@mkdir -p $(BIN_DIR)
	@echo "==> Линковка ядра: $@"
	$(LD) $(LDFLAGS) $(OBJS) -o $@

# Компиляция C файлов
$(OBJ_DIR)/%.o: src/%.c | $(LIMINE_BIN)
	@mkdir -p $(dir $@)
	@echo "==> Компиляция: $<"
	$(CC) $(CFLAGS) -c $< -o $@

# Ассемблирование S файлов
$(OBJ_DIR)/%.s.o: src/%.S | $(LIMINE_BIN)
	@mkdir -p $(dir $@)
	@echo "==> Ассемблирование: $<"
	$(CC) $(CFLAGS) -c $< -o $@

# Подготовка утилиты Limine
$(LIMINE_BIN):
	@if [ ! -d "$(LIMINE_DIR)" ]; then \
		echo "==> Клонирование Limine ($(LIMINE_BRANCH))..."; \
		mkdir -p external; \
		git clone https://github.com --branch=$(LIMINE_BRANCH) --depth=1 $(LIMINE_DIR); \
	fi
	@echo "==> Сборка утилиты Limine..."
	$(MAKE) -C $(LIMINE_DIR)
�

