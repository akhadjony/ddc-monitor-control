ifeq ($(OS),Windows_NT)
TARGET_OS ?= windows
else ifeq ($(shell uname -s),Darwin)
TARGET_OS ?= macos
else
TARGET_OS ?= linux
endif

WARN := -Wall -Wextra -Werror
HOST_FLAGS := -O2
TEST_FLAGS := -O1 -g -std=c11 -Isrc -Itests
TESTS := $(wildcard tests/test_*.c)
ifeq ($(TARGET_OS),windows)
EXE := .exe
HOST_FLAGS += -std=c11 -static
LDLIBS := -ldxva2 -luser32 -lsetupapi -ladvapi32
else
TEST_FLAGS += -fsanitize=address,undefined
TESTS := $(filter-out tests/test_windows_%.c,$(TESTS))
ifeq ($(TARGET_OS),macos)
CC ?= clang
HOST_FLAGS += -arch arm64 -mmacosx-version-min=12.0
LDLIBS := -framework IOKit -framework CoreFoundation
else
HOST_FLAGS += -std=c11 -D_DEFAULT_SOURCE
TEST_FLAGS += -D_DEFAULT_SOURCE
endif
endif

PORTABLE := $(filter-out src/platform_%.c src/host_main.c,$(wildcard src/*.c))
CORE := $(PORTABLE) src/platform_$(TARGET_OS).c
HEADERS := $(wildcard src/*.h)
BINS := $(patsubst tests/%.c,build/%$(EXE),$(TESTS))

.PHONY: all test clean

all: build/ddc-host$(EXE)

build:
	mkdir -p build

build/ddc-host$(EXE): $(CORE) src/host_main.c $(HEADERS) Makefile | build
	$(CC) $(WARN) $(HOST_FLAGS) -o $@ $(CORE) src/host_main.c $(LDLIBS)

build/test_%$(EXE): tests/test_%.c $(CORE) $(HEADERS) $(wildcard tests/*.h tests/fixtures/*.h) Makefile | build
	$(CC) $(WARN) $(TEST_FLAGS) -o $@ $< $(CORE) $(LDLIBS)

test: $(BINS)
	@set -e; for bin in $(BINS); do ./$$bin; done

clean:
	rm -rf build
