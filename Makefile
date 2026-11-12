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
.PHONY: $(IN_CONTAINER_GOALS) clean distclean run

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

else
# Контейнер


C_SRCS   = $(wildcard src/*.c src/*/*.c)
# Находим файлы ассемблера и .S (заглавные), и .s (строчные)
ASM_SRCS = $(wildcard src/*.S src/*/*.S src/*.s src/*/*.s)

# Генерируем пути к объектным файлам для Си и для Ассемблера
OBJS = $(patsubst src/%.c, $(OBJ_DIR)/%.o, $(C_SRCS)) \
       $(patsubst src/%.S, $(OBJ_DIR)/%.s.o, $(patsubst src/%.s, $(OBJ_DIR)/%.s.o, $(ASM_SRCS)))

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

LDFLAGS = -nostdlib -static -m elf_x86_64 -z max-page-size=0x1000 -T config/linker.ld

QEMUFLAGS = -M q35 -m 2G -serial stdio -no-reboot -no-shutdown

.PHONY: all kernel iso run_only run run_iso clean distclean

# ==============================================================================
# USER COMMANDS (INTERFACE)
# ==============================================================================

all: run
.PHONY: all iso clean distclean

kernel: $(KERNEL_ELF)

iso: $(IMAGE_ISO)

run_only:
	qemu-system-x86_64 -cdrom $(IMAGE_ISO) $(QEMUFLAGS)

run: iso
	qemu-system-x86_64 -cdrom $(IMAGE_ISO) $(QEMUFLAGS)

run_iso: $(IMAGE_ISO)
	qemu-system-x86_64 -cdrom $(IMAGE_ISO) $(QEMUFLAGS)

clean:
	@echo "==> Cleaning build directory..."
	rm -rf build/

distclean: clean
	@echo "==> Cleaning external dependencies..."
	rm -rf external/limine


# ==============================================================================
# INTERNAL BUILD RULES
# ==============================================================================

$(IMAGE_ISO): $(KERNEL_ELF) config/limine.conf | $(LIMINE_BIN)
	@echo "==> Preparing disk files..."
	@rm -rf $(ISO_ROOT)
	@mkdir -p $(ISO_ROOT)/boot/limine

	# Копируем ядро и конфигурационный файл
	@cp $(KERNEL_ELF) $(ISO_ROOT)/boot/kernel.elf
	@cp config/limine.conf $(ISO_ROOT)/boot/limine/limine.conf

	# Копируем системные стадии загрузки Limine
	@cp $(LIMINE_DIR)/limine-bios.sys \
	    $(LIMINE_DIR)/limine-bios-cd.bin \
	    $(LIMINE_DIR)/limine-uefi-cd.bin $(ISO_ROOT)/boot/limine/
	
	@echo "==> Packing ISO via xorriso..."
	@xorriso -as mkisofs -b boot/limine/limine-bios-cd.bin \
	        -no-emul-boot -boot-load-size 4 -boot-info-table \
	        --efi-boot boot/limine/limine-uefi-cd.bin \
	        -efi-boot-part --efi-boot-image --protective-msdos-label \
	        $(ISO_ROOT) -o $(IMAGE_ISO)
	
	@echo "==> Writing boot sectors..."

	@./$(LIMINE_BIN) bios-install $(IMAGE_ISO)
	@echo "[OK] Image ready: $(IMAGE_ISO)"

$(KERNEL_ELF): $(OBJS) config/linker.ld
	@mkdir -p $(BIN_DIR)
	@echo "==> Linking kernel: $@"
	$(LD) $(LDFLAGS) $(OBJS) -o $@

$(OBJ_DIR)/%.o: src/%.c | $(LIMINE_BIN)
	@mkdir -p $(dir $@)
	@echo "==> Compiling: $<"
	$(CC) $(CFLAGS) -c $< -o $@

# Универсальное правило сборки для .S и .s файлов ассемблера
$(OBJ_DIR)/%.s.o: src/%.S | $(LIMINE_BIN)
	@mkdir -p $(dir $@)
	@echo "==> Assembling: $<"
	$(CC) $(CFLAGS) -c $< -o $@

$(OBJ_DIR)/%.s.o: src/%.s | $(LIMINE_BIN)
	@mkdir -p $(dir $@)
	@echo "==> Assembling: $<"
	$(CC) $(CFLAGS) -c $< -o $@

$(LIMINE_BIN):
	@if [ ! -d "$(LIMINE_DIR)" ]; then \
		echo "==> Cloning Limine ($(LIMINE_BRANCH))..."; \
		mkdir -p external; \
		git clone https://github.com/limine-bootloader/limine.git --branch=$(LIMINE_BRANCH) --depth=1 $(LIMINE_DIR); \
	fi
	@echo "==> Building Limine tools..."
	$(MAKE) -C $(LIMINE_DIR)

endif
