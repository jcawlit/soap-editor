# soap — a lean modal terminal editor. Zero dependencies: just a C11 compiler and make.

CC      ?= cc
PREFIX  ?= /usr/local

CSTD    := -std=c11 -D_POSIX_C_SOURCE=200809L
WARN    := -Wall -Wextra -Werror -Wpedantic
CFLAGS  ?= -O2
LDLIBS  := -lutil   # forkpty() for :term (part of glibc / musl, not a dependency)
SAN     := -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer

SRC     := $(wildcard src/*.c)
WIKI    := $(sort $(wildcard docs/wiki/*.md))
GEN     := build/wiki_pages.c   # the :wiki pages, generated from $(WIKI)
LIB_SRC := $(filter-out src/main.c,$(SRC)) $(GEN)
OBJ     := $(SRC:src/%.c=build/%.o) build/wiki_pages.o

.PHONY: all debug test install uninstall clean

all: soap

soap: $(OBJ)
	$(CC) $(CSTD) $(WARN) $(CFLAGS) -o $@ $(OBJ) $(LDLIBS)

build/%.o: src/%.c | build
	$(CC) $(CSTD) $(WARN) $(CFLAGS) -MMD -MP -c $< -o $@

build/wiki_pages.o: $(GEN) src/wiki.h
	$(CC) $(CSTD) $(WARN) $(CFLAGS) -Isrc -c $(GEN) -o $@

build:
	mkdir -p build

# docs/wiki/*.md -> C string tables, so the wiki works offline from the binary.
build/wikigen: tools/wikigen.c | build
	$(CC) $(CSTD) $(WARN) -O1 -o $@ $<

$(GEN): build/wikigen $(WIKI)
	./build/wikigen $(WIKI) > $@.tmp && mv $@.tmp $@

# Unoptimised binary with ASan + UBSan, for poking at crashes by hand.
debug: $(SRC) $(GEN) | build
	$(CC) $(CSTD) $(WARN) -O0 -g $(SAN) -Isrc -o soap-debug $(SRC) $(GEN) $(LDLIBS)

# Unit tests always run under ASan + UBSan (leak checking included).
test: build/test_soap
	ASAN_OPTIONS=detect_leaks=1:abort_on_error=1 UBSAN_OPTIONS=print_stacktrace=1 ./build/test_soap

TEST_SRC := $(wildcard tests/*.c)

build/test_soap: $(TEST_SRC) tests/test.h $(LIB_SRC) $(wildcard src/*.h) | build
	$(CC) $(CSTD) $(WARN) -O1 -g $(SAN) -Isrc -o $@ $(TEST_SRC) $(LIB_SRC) $(LDLIBS)

install: soap
	install -d $(DESTDIR)$(PREFIX)/bin
	install -m 755 soap $(DESTDIR)$(PREFIX)/bin/soap

uninstall:
	rm -f $(DESTDIR)$(PREFIX)/bin/soap

clean:
	rm -rf build soap soap-debug

-include $(OBJ:.o=.d)
