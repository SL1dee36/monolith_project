# ==============================================================================
# @file tests.mk
# @brief Сценарий сборки и запуска модульных host-тестов (GoogleTest + Sanitizer).
#
# Зачем нужен этот файл:
#   Тестировать логику аллокаторов (PMM, VMM, Heap), парсеров (ACPI, Memmap) и
#   драйверов (PIC, UART, Keyboard) внутри эмулятора QEMU медленно и сложно. `tests.mk`
#   компилирует модули ядра обычным компилятором хоста (`cc`/`c++`) как пользовательские
#   программы и связывает их с тестами на фреймворке GoogleTest (`tests/test_*.cpp`).
#   Привилегированные операции (`inb`/`outb`, `cli`/`sti`) подменяются заглушками из
#   `tests/mocks/include/`.
#
# Как это работает:
#   - Флаг `-fsanitize=address,undefined` включает AddressSanitizer (ASan) и UBSan:
#     любой выход за границы массива, утечка или неопределённое поведение мгновенно
#     ловятся при прогоне `make test`.
#   - Флаг `-fno-builtin` не даёт компилятору подменять наши `kmemcpy`/`kmemset` на
#     системные функции из `libc`.
# ==============================================================================

# Host unit tests: make test
HOSTCC  ?= cc
HOSTCXX ?= c++
TEST_BUILD := build/tests

# Общие флаги для C и C++ и проверки памяти.
TEST_SANFLAGS := -fsanitize=address,undefined -fno-sanitize-recover=all
TEST_COMMON := -Wall -Wextra -Werror -g -O1 -fno-builtin -Iinclude $(TEST_SANFLAGS)
TEST_CFLAGS := -std=gnu11 $(TEST_COMMON)
TEST_CXXFLAGS := -std=c++17 $(TEST_COMMON) -pthread

# GoogleTest: при необходимости переопределить пути и библиотеки.
GTEST_CFLAGS ?= $(shell pkg-config --cflags gtest_main 2>/dev/null)
GTEST_LIBS ?= $(shell pkg-config --libs gtest_main 2>/dev/null || echo '-lgtest_main -lgtest -pthread')

# Обычные C-тесты и тесты GoogleTest.
C_TESTS := $(patsubst tests/test_%.c,%,$(wildcard tests/test_*.c))
CPP_TESTS := $(patsubst tests/test_%.cpp,%,$(wildcard tests/test_*.cpp))

# Не допускаем конфликтов имён и пустого набора тестов.
ifneq ($(filter $(C_TESTS),$(CPP_TESTS)),)
$(error Duplicate C/C++ test names: $(filter $(C_TESTS),$(CPP_TESTS)))
endif

# По умолчанию связываем тест с одноимённым модулем ядра.
# Для модулей с дополнительными зависимостями задайте name_SRC явно.
# Зависимости host-тестов кучи.
heap_SRC := src/mm/heap.c

# Основной модуль VMM; дополнительные объекты подключаются при линковке.
vmm_SRC := src/mm/vmm.c

$(foreach t,$(C_TESTS) $(CPP_TESTS),$(eval $(t)_SRC ?= $(shell find src -name '$(t).c')))


# Заголовок Limine нужен только host-тестам memmap.
TEST_LIMINE_DIR ?= external/limine
TEST_LIMINE_HEADER := $(TEST_LIMINE_DIR)/limine.h


TEST_BINS := $(addprefix $(TEST_BUILD)/test_,$(C_TESTS) $(CPP_TESTS))
TEST_HDRS := $(shell find include -name '*.h')
CPP_LIB_OBJS := $(addprefix $(TEST_BUILD)/obj/,$(addsuffix .o,$(CPP_TESTS)))
CPP_TEST_OBJS := $(addprefix $(TEST_BUILD)/obj/test_,$(addsuffix .o,$(CPP_TESTS)))

.PHONY: test test-conv test-string
# Запуск всех тестов; остановка при первой ошибке.
test: $(TEST_BINS)
	@test -n "$(strip $(TEST_BINS))" || { echo "No host tests found"; exit 1; }
	@set -e; for t in $^; do echo "==> $$t"; ./$$t; done

# Запуск отдельных наборов GoogleTest.
test-conv: $(TEST_BUILD)/test_conv
	./$<

test-string: $(TEST_BUILD)/test_string
	./$<

# Существующие C-тесты собираются по прежней схеме.
.SECONDEXPANSION:
$(addprefix $(TEST_BUILD)/test_,$(C_TESTS)): $(TEST_BUILD)/test_%: tests/test_%.c $$($$*_SRC) $(TEST_HDRS)
	@mkdir -p $(@D)
	$(HOSTCC) $(TEST_CFLAGS) $(filter %.c,$^) -o $@

# Реализации библиотек компилируются как C.
$(CPP_LIB_OBJS): $(TEST_BUILD)/obj/%.o: $$($$*_SRC) $(TEST_HDRS)
	@mkdir -p $(@D)
	$(HOSTCC) $(TEST_CFLAGS) -c $< -o $@

# Тесты GoogleTest компилируются как C++.
$(CPP_TEST_OBJS): $(TEST_BUILD)/obj/test_%.o: tests/test_%.cpp $(TEST_HDRS)
	@mkdir -p $(@D)
	$(HOSTCXX) $(TEST_CXXFLAGS) $(GTEST_CFLAGS) -c $< -o $@

# Линковка через C++ с GoogleTest и санитайзерами.
$(addprefix $(TEST_BUILD)/test_,$(CPP_TESTS)): $(TEST_BUILD)/test_%: $(TEST_BUILD)/obj/test_%.o $(TEST_BUILD)/obj/%.o
	@mkdir -p $(@D)
	$(HOSTCXX) $(TEST_SANFLAGS) $^ $(GTEST_LIBS) -pthread -o $@

# Для host-тестов достаточно заголовка; сборка загрузчика не нужна.
$(TEST_LIMINE_HEADER):
	@if [ ! -f "$@" ]; then \
	    git clone --depth=1 --branch=v8.x-binary https://github.com/limine-bootloader/limine.git $(TEST_LIMINE_DIR); \
	fi
	@test -f "$@"

$(TEST_BUILD)/obj/memmap.o: TEST_CFLAGS += -I$(TEST_LIMINE_DIR)
$(TEST_BUILD)/obj/test_memmap.o: TEST_CXXFLAGS += -I$(TEST_LIMINE_DIR)
$(TEST_BUILD)/obj/memmap.o $(TEST_BUILD)/obj/test_memmap.o: | $(TEST_LIMINE_HEADER)
ifneq ($(filter memmap,$(CPP_TESTS)),)
$(TEST_BUILD)/test_memmap: $(TEST_BUILD)/obj/conv.o
endif

.PHONY: test-memmap
test-memmap: $(TEST_BUILD)/test_memmap
	./$<

# PMM использует настоящие библиотеки, memmap подменяется в test_pmm.cpp.
ifneq ($(filter pmm,$(CPP_TESTS)),)
$(TEST_BUILD)/test_pmm: $(TEST_BUILD)/obj/conv.o $(TEST_BUILD)/obj/string.o
endif

.PHONY: test-pmm
test-pmm: $(TEST_BUILD)/test_pmm
	./$<

# Host-режим кучи: без привилегированных инструкций процессора.
$(TEST_BUILD)/obj/heap.o: TEST_CFLAGS += -DMONOLITH_HOST_TEST
ifneq ($(filter heap,$(CPP_TESTS)),)
$(TEST_BUILD)/test_heap: $(TEST_BUILD)/obj/conv.o $(TEST_BUILD)/obj/string.o
endif

.PHONY: test-heap
test-heap: $(TEST_BUILD)/test_heap
	./$<

# Подмена аппаратных операций только для тестов клавиатуры.
KEYBOARD_MOCKS := tests/mocks/include/arch/io.h tests/mocks/include/idt/idt.h
$(TEST_BUILD)/obj/keyboard.o: TEST_CFLAGS := -Itests/mocks/include $(TEST_CFLAGS)
$(TEST_BUILD)/obj/test_keyboard.o: TEST_CXXFLAGS := -Itests/mocks/include $(TEST_CXXFLAGS)
$(TEST_BUILD)/obj/keyboard.o $(TEST_BUILD)/obj/test_keyboard.o: $(KEYBOARD_MOCKS)

.PHONY: test-keyboard
test-keyboard: $(TEST_BUILD)/test_keyboard
	./$<

# Подмена портов ввода-вывода только для host-тестов UART.
SERIAL_MOCKS := tests/mocks/include/arch/io.h
$(TEST_BUILD)/obj/serial.o: TEST_CFLAGS := -Itests/mocks/include $(TEST_CFLAGS)
$(TEST_BUILD)/obj/test_serial.o: TEST_CXXFLAGS := -Itests/mocks/include $(TEST_CXXFLAGS)
$(TEST_BUILD)/obj/serial.o $(TEST_BUILD)/obj/test_serial.o: $(SERIAL_MOCKS)

.PHONY: test-serial
test-serial: $(TEST_BUILD)/test_serial
	./$<

# Host-режим VMM: подмена CR3 и invlpg.
$(TEST_BUILD)/obj/vmm.o: TEST_CFLAGS += -DMONOLITH_HOST_TEST
ifneq ($(filter vmm,$(CPP_TESTS)),)
$(TEST_BUILD)/test_vmm: $(TEST_BUILD)/obj/conv.o $(TEST_BUILD)/obj/string.o
endif

.PHONY: test-vmm
test-vmm: $(TEST_BUILD)/test_vmm
	./$<

# Подмена аппаратных операций только для host-тестов PIC.
PIC_MOCKS := tests/mocks/include/arch/io.h tests/mocks/include/idt/idt.h
$(TEST_BUILD)/obj/pic.o: TEST_CFLAGS := -Itests/mocks/include $(TEST_CFLAGS)
$(TEST_BUILD)/obj/test_pic.o: TEST_CXXFLAGS := -Itests/mocks/include $(TEST_CXXFLAGS)
$(TEST_BUILD)/obj/pic.o $(TEST_BUILD)/obj/test_pic.o: $(PIC_MOCKS)

.PHONY: test-pic
test-pic: $(TEST_BUILD)/test_pic
	./$<

# Запуск host-тестов IDT; IRQ и ассемблер подменяются в test_idt.cpp.
.PHONY: test-idt
test-idt: $(TEST_BUILD)/test_idt
	./$<

# Host-тесты ACPI: Limine, сброс состояния и отключение аппаратного VMM.
$(TEST_BUILD)/obj/acpi.o: TEST_CFLAGS += -DMONOLITH_HOST_TEST -I$(TEST_LIMINE_DIR)
$(TEST_BUILD)/obj/test_acpi.o: TEST_CXXFLAGS += -DMONOLITH_HOST_TEST -I$(TEST_LIMINE_DIR)
$(TEST_BUILD)/obj/acpi.o $(TEST_BUILD)/obj/test_acpi.o: | $(TEST_LIMINE_HEADER)

ifneq ($(filter acpi,$(CPP_TESTS)),)
$(TEST_BUILD)/test_acpi: $(TEST_BUILD)/obj/conv.o $(TEST_BUILD)/obj/string.o
endif

.PHONY: test-acpi
test-acpi: $(TEST_BUILD)/test_acpi
	./$<

# kprintf: UART подменяется в test_kprintf.cpp, аппаратный serial.c не нужен.
.PHONY: test-kprintf
test-kprintf: $(TEST_BUILD)/test_kprintf
	./$<
