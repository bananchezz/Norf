CC ?= cc
CFLAGS ?= -O3
PREFIX ?= /usr/local
BINDIR ?= $(PREFIX)/bin
CPPFLAGS += -Ibuild
ifeq ($(shell uname -s),Linux)
LDLIBS += -ldl
endif
WARNINGS = -Wall -Wextra -Wpedantic
SOURCES := $(sort $(wildcard src/*.c))
HEADERS := $(wildcard src/*.h)
OBJECTS := $(SOURCES:src/%.c=build/%.o)

.PHONY: all clean install test integration sanitize bench dist release verify-release

all: norf

# Build the embedded package program before compiling its translation unit.
norf: $(OBJECTS)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $^ $(LDLIBS) -lm

build:
	mkdir -p $@

build/embed: scripts/embed.c | build
	$(CC) -std=c11 -O2 $< -o $@

build/pkg.inc: src/pkg.norf build/embed
	./build/embed $< $@

build/pkg.o: build/pkg.inc

build/%.o: src/%.c $(HEADERS) Makefile | build
	$(CC) $(CPPFLAGS) $(CFLAGS) -std=c11 $(WARNINGS) -c $< -o $@

integration: norf
	python3 tests/check-tools.py ./norf
	python3 tests/check-packages.py ./norf
	python3 tests/check-http.py ./norf --tls
	python3 tests/check-web.py ./norf
	python3 tests/check-telegram.py ./norf

test: norf
	sh tests/run.sh ./norf

bench: norf
	./norf benchmarks/workloads.norf

build/norf-sanitize: build/pkg.inc $(SOURCES) $(HEADERS) Makefile | build
	$(CC) $(CPPFLAGS) -std=c11 -O1 -g $(WARNINGS) -fno-omit-frame-pointer \
		-fsanitize=address,undefined -fno-sanitize-recover=all $(SOURCES) -o $@ $(LDLIBS) -lm

sanitize: build/norf-sanitize
	sh tests/run.sh ./build/norf-sanitize

install: norf
	install -d "$(DESTDIR)$(BINDIR)"
	install -m 755 norf norf-pkg "$(DESTDIR)$(BINDIR)/"

release: test
	sh scripts/release.sh
	sh tests/check-release.sh

verify-release:
	sh tests/check-release.sh

dist: test
	sh scripts/package.sh ./norf

clean:
	$(RM) $(OBJECTS) norf build/norf-sanitize build/norf-static
