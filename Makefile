CC ?= gcc
CFLAGS ?= -std=c11 -O2 -g -Wall -Wextra -Wpedantic -Werror
CPPFLAGS += -Iinclude
SOURCES = src/main.c src/proc_parser.c src/output.c

.PHONY: all clean test
all: procprof
procprof: $(SOURCES) include/procprof.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(SOURCES) -o $@
test: procprof
	python3 tests/run_tests.py
clean:
	rm -f procprof
