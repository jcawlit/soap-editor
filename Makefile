# trim — a lean modal terminal editor. Zero dependencies: just a C11 compiler and make.

CC      ?= cc
PREFIX  ?= /usr/local

CSTD    := -std=c11 -D_POSIX_C_SOURCE=200809L
WARN    := -Wall -Wextra -Werror -Wpedantic
CFLAGS  ?= -O2
LDLIBS  := -lutil   # forkpty() for :term (part of glibc / musl, not a dependency)
SAN     := -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer

SRC     := $(wildcard src/*.c)
LIB_SRC := $(filter-out src/main.c,$(SRC))
OBJ     := $(SRC:src/%.c=build/%.o)

.PHONY: all debug test install uninstall clean

all: trim

trim: $(OBJ)
	$(CC) $(CSTD) $(WARN) $(CFLAGS) -o $@ $(OBJ) $(LDLIBS)

build/%.o: src/%.c | build
	$(CC) $(CSTD) $(WARN) $(CFLAGS) -MMD -MP -c $< -o $@

build:
	mkdir -p build

# Unoptimised binary with ASan + UBSan, for poking at crashes by hand.
debug: $(SRC) | build
	$(CC) $(CSTD) $(WARN) -O0 -g $(SAN) -o trim-debug $(SRC) $(LDLIBS)

# Unit tests always run under ASan + UBSan (leak checking included).
test: build/test_trim
	ASAN_OPTIONS=detect_leaks=1:abort_on_error=1 UBSAN_OPTIONS=print_stacktrace=1 ./build/test_trim

build/test_trim: tests/test_main.c $(LIB_SRC) $(wildcard src/*.h) | build
	$(CC) $(CSTD) $(WARN) -O1 -g $(SAN) -Isrc -o $@ tests/test_main.c $(LIB_SRC) $(LDLIBS)

install: trim
	install -d $(DESTDIR)$(PREFIX)/bin
	install -m 755 trim $(DESTDIR)$(PREFIX)/bin/trim

uninstall:
	rm -f $(DESTDIR)$(PREFIX)/bin/trim

clean:
	rm -rf build trim trim-debug

-include $(OBJ:.o=.d)
