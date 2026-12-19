CC ?= gcc
CFLAGS ?= -std=c11 -O2 -g -Wall -Wextra -Wpedantic -Werror
CPPFLAGS += -Isrc
SOURCES = src/main.c src/proc_parser.c src/output.c

.PHONY: all clean
all: procprof
procprof: $(SOURCES) src/procprof.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(SOURCES) -o $@
clean:
	rm -f procprof
