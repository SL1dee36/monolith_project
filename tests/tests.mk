# Host unit tests. Add "include tests/tests.mk" at the END of the root Makefile,
# otherwise "test" becomes the default goal.

HOSTCC      ?= cc
TEST_BUILD  := build/tests
TEST_CFLAGS := -std=gnu11 -Wall -Wextra -Werror -g -O1 -fno-builtin \
               -fsanitize=address,undefined -fno-sanitize-recover=all -Iinclude

# New module: add its name here, a <name>_SRC line and tests/test_<name>.c
TESTS      := string conv idt
string_SRC := $(shell find src -name string.c)
conv_SRC   := $(shell find src -name conv.c -o -name string.c)
idt_SRC    := $(shell find src -name idt.c)

TEST_BINS := $(TESTS:%=$(TEST_BUILD)/test_%)
TEST_HDRS := $(shell find include -name '*.h')

.PHONY: test
test: $(TEST_BINS)
	@set -e; for t in $^; do echo "==> $$t"; ./$$t; done

.SECONDEXPANSION:
$(TEST_BUILD)/test_%: tests/test_%.c $$($$*_SRC) $(TEST_HDRS)
	@mkdir -p $(@D)
	$(HOSTCC) $(TEST_CFLAGS) $(filter %.c,$^) -o $@
