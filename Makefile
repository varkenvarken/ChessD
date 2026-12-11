CC ?= cc
CFLAGS ?= -O2 -g
WARNINGS = -std=c11 -Wall -Wextra -Wpedantic
CPPFLAGS = -D_POSIX_C_SOURCE=200809L -Iinclude -Isrc/uci
LDLIBS = -pthread
ENGINE = src/engine/chess.c src/engine/eval.c src/engine/search.c
BOOK = src/uci/book_epd.c
CONFIG = src/uci/config.c

.PHONY: all clean test

all: chessd

chessd: $(ENGINE) $(BOOK) $(CONFIG) src/uci/main.c
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) $^ -o $@ $(LDLIBS)

test_engine: $(ENGINE) $(BOOK) $(CONFIG) tests/test_engine.c
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) $^ -o $@ $(LDLIBS)

test: chessd test_engine
	./test_engine
	printf 'uci\nisready\nposition startpos\ngo depth 1\nquit\n' | ./chessd | grep -q 'bestmove '

clean:
	rm -f chessd test_engine
