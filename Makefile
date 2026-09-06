# Makefile for MonolithOS

CC ?= gcc
LD ?= ld
QEMU ?= qemu-system-x86_64

CFLAGS = -Wall -Wextra -std=c11 -ffreestanding \
         -fno-stack-protector -fno-stack-check -fno-lto -fPIE \
         -m64 -march=x86-64 -mno-80387 -mno-mmx -mno-sse -mno-sse2 -mno-red-zone \
         -Ikernel/include

LDFLAGS = -m elf_x86_64 -nostdlib -static -pie \
          --no-dynamic-linker -z text -z max-page-size=0x1000 \
          -T linker.ld

QEMUFLAGS = -m 512M \
            -serial stdio \
            -no-reboot \
            -no-shutdown

SRC_C = kernel/src/main.c \
        kernel/src/serial.c \
        kernel/src/framebuffer.c

OBJ = $(SRC_C:.c=.o)
KERNEL_ELF = bin/kernel.elf
ISO_IMAGE = bin/monolith.iso

.PHONY: all clean run debug iso help limine

ifeq ($(OS),Windows_NT)
    MKDIR_BIN = if not exist "bin" mkdir "bin"
    MKDIR_ISO = if not exist "iso_root\boot" mkdir "iso_root\boot"
else
    MKDIR_BIN = mkdir -p bin
    MKDIR_ISO = mkdir -p iso_root/boot
endif

all: $(KERNEL_ELF)

$(KERNEL_ELF): $(OBJ)
	@$(MKDIR_BIN)
	$(LD) $(LDFLAGS) $(OBJ) -o $@
	@echo "[OK] Kernel linked: $@"

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

# Download and compile limine if not present locally
limine:
	@if [ ! -d "limine" ]; then \
		git clone https://github.com/limine-bootloader/limine.git --branch=v8.x-binary --depth=1; \
		make -C limine; \
	fi

# Package kernel into bootable Limine ISO
iso: $(KERNEL_ELF) limine
	@mkdir -p iso_root/boot
	@cp $(KERNEL_ELF) iso_root/boot/
	@cp boot/limine.conf iso_root/boot/
	@cp limine/limine-bios.sys limine/limine-bios-cd.bin limine/limine-uefi-cd.bin iso_root/boot/
	@xorriso -as mkisofs -b boot/limine-bios-cd.bin \
		-no-emul-boot -boot-load-size 4 -boot-info-table \
		--efi-boot boot/limine-uefi-cd.bin \
		-efi-boot-part --efi-boot-image --protective-msdos-label \
		iso_root -o $(ISO_IMAGE)
	@./limine/limine bios-install $(ISO_IMAGE)
	@echo "[OK] Bootable ISO created: $(ISO_IMAGE)"

# Run in QEMU
run: iso
	$(QEMU) -cdrom $(ISO_IMAGE) $(QEMUFLAGS)

# Run with GDB waiting on port 1234
debug: iso
	$(QEMU) -cdrom $(ISO_IMAGE) $(QEMUFLAGS) -s -S

clean:
	rm -rf $(OBJ) bin iso_root

help:
	@echo "MonolithOS Build System Commands:"
	@echo "  make         - Compile the kernel ELF binary"
	@echo "  make iso     - Create bootable hybrid ISO using Limine"
	@echo "  make run     - Build and boot in QEMU with COM1 serial logging"
	@echo "  make debug   - Start QEMU and freeze CPU for GDB connection (:1234)"
	@echo "  make clean   - Remove build artifacts and binaries"
