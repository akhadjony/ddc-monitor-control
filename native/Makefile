CC ?= clang
BUILD := build
CORE := src/ddc_proto.c src/ddc.c src/mock_monitor.c
HEADERS := $(wildcard src/*.h)
WARN := -Wall -Wextra -Werror
MIN_OS := -mmacosx-version-min=12.0

.PHONY: all test clean

all: $(BUILD)/ddc-host

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/ddc-host: $(CORE) src/iokit_displays.c src/host.m $(HEADERS) | $(BUILD)
	$(CC) -O2 -arch arm64 $(WARN) -fobjc-arc $(MIN_OS) -o $@ $(CORE) src/iokit_displays.c src/host.m \
		-framework Foundation -framework IOKit -framework CoreFoundation

$(BUILD)/test_native: tests/test_native.c $(CORE) $(HEADERS) | $(BUILD)
	$(CC) -O1 -g $(WARN) -std=c11 -fsanitize=address,undefined -Isrc -o $@ tests/test_native.c $(CORE)

test: $(BUILD)/test_native
	./$(BUILD)/test_native

clean:
	rm -rf $(BUILD)
