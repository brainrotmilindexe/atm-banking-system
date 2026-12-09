CC      ?= gcc
CFLAGS  ?= -std=c11 -Wall -Wextra -Wpedantic -O2 -Isrc
SRC     := $(wildcard src/*.c)
CORE    := $(filter-out src/main.c src/api.c,$(SRC))

all: bin/atm bin/atm_api

bin:
	mkdir -p bin

bin/atm: $(CORE) src/main.c | bin
	$(CC) $(CFLAGS) -o $@ $^

bin/atm_api: $(CORE) src/api.c | bin
	$(CC) $(CFLAGS) -o $@ $^

test: all
	python3 tests/test_api.py
	python3 tests/test_terminal.py
	python3 tests/test_audit.py

test-print: all
	python3 tests/test_print.py

clean:
	rm -rf bin data

.PHONY: all test test-print clean
