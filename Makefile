# Mini allocator build.
#
#   make                      build build/demo
#   make run                  build and run the demo
#   make step                 run the demo, pausing after each section (press Enter)
#   make test                 build and run all tests (tests, test_free, test_stress)
#   make debug                build and run all tests and the demo with ASan + UBSan
#   make test-free            build and run Person A's my_free checks
#   make test-stress          build and run the random alloc/free stress test
#   make clean                remove build/
#
# Every target accepts a different heap size, e.g.  make HEAP_SIZE=4096 test
# The stress test accepts a step count:         make STRESS_STEPS=500000 test-stress
# Changing HEAP_SIZE, STRESS_STEPS (or CC/CFLAGS) between runs triggers a rebuild.

CC        = cc
HEAP_SIZE = 1048576

CPPFLAGS    = -Iinclude -Isrc -DHEAP_SIZE=$(HEAP_SIZE)
ifdef STRESS_STEPS
CPPFLAGS   += -DSTRESS_STEPS=$(STRESS_STEPS)
endif
CFLAGS      = -std=c17 -Wall -Wextra -Wpedantic -Werror -fno-strict-aliasing
DEBUG_FLAGS = -g -O0 -fsanitize=address,undefined -fno-sanitize-recover=all \
              -fno-omit-frame-pointer

# Allocator sources: every src/*.c except the demo's main.c, so new files
# (alloc.c, heap_check.c, heap_print.c, free.c) are picked up automatically.
LIB_SRC = $(filter-out src/main.c,$(wildcard src/*.c))
HEADERS = include/my_alloc.h src/internal.h

BUILD = build
DBG   = build/debug

RELEASE_CMD = $(CC) $(CPPFLAGS) $(CFLAGS)
DEBUG_CMD   = $(CC) $(CPPFLAGS) $(CFLAGS) $(DEBUG_FLAGS)

all: $(BUILD)/demo

run: $(BUILD)/demo
	./$(BUILD)/demo

step: $(BUILD)/demo
	./$(BUILD)/demo --step

test: $(BUILD)/tests $(BUILD)/test_free $(BUILD)/test_stress
	./$(BUILD)/tests
	./$(BUILD)/test_free
	./$(BUILD)/test_stress

debug: $(DBG)/tests $(DBG)/test_free $(DBG)/test_stress $(DBG)/demo
	./$(DBG)/tests
	./$(DBG)/test_free
	./$(DBG)/test_stress
	./$(DBG)/demo

$(BUILD)/demo: src/main.c $(LIB_SRC) $(HEADERS) $(BUILD)/flags
	$(RELEASE_CMD) src/main.c $(LIB_SRC) -o $@

$(BUILD)/tests: tests/test_main.c $(LIB_SRC) $(HEADERS) $(BUILD)/flags
	$(RELEASE_CMD) tests/test_main.c $(LIB_SRC) -o $@

test-free: $(BUILD)/test_free
	./$(BUILD)/test_free

$(BUILD)/test_free: tests/test_free.c $(LIB_SRC) $(HEADERS) $(BUILD)/flags
	$(RELEASE_CMD) tests/test_free.c $(LIB_SRC) -o $@

test-stress: $(BUILD)/test_stress
	./$(BUILD)/test_stress

$(BUILD)/test_stress: tests/test_stress.c $(LIB_SRC) $(HEADERS) $(BUILD)/flags
	$(RELEASE_CMD) tests/test_stress.c $(LIB_SRC) -o $@

$(DBG)/demo: src/main.c $(LIB_SRC) $(HEADERS) $(DBG)/flags
	$(DEBUG_CMD) src/main.c $(LIB_SRC) -o $@

$(DBG)/tests: tests/test_main.c $(LIB_SRC) $(HEADERS) $(DBG)/flags
	$(DEBUG_CMD) tests/test_main.c $(LIB_SRC) -o $@

$(DBG)/test_free: tests/test_free.c $(LIB_SRC) $(HEADERS) $(DBG)/flags
	$(DEBUG_CMD) tests/test_free.c $(LIB_SRC) -o $@

$(DBG)/test_stress: tests/test_stress.c $(LIB_SRC) $(HEADERS) $(DBG)/flags
	$(DEBUG_CMD) tests/test_stress.c $(LIB_SRC) -o $@

# Flag stamps: rewritten only when the compile command changes, so e.g.
# "make HEAP_SIZE=4096 test" after "make test" rebuilds instead of reusing
# a binary compiled for the old heap size.
$(BUILD)/flags: FORCE
	@mkdir -p $(@D)
	@echo '$(RELEASE_CMD)' | cmp -s - $@ || echo '$(RELEASE_CMD)' > $@

$(DBG)/flags: FORCE
	@mkdir -p $(@D)
	@echo '$(DEBUG_CMD)' | cmp -s - $@ || echo '$(DEBUG_CMD)' > $@

clean:
	rm -rf $(BUILD)

.PHONY: all run step test test-free test-stress debug clean FORCE
