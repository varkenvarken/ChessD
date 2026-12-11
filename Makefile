CC ?= cc
CFLAGS ?= -O2 -g
WARNINGS = -std=c11 -Wall -Wextra -Wpedantic
CPPFLAGS = -D_POSIX_C_SOURCE=200809L -Iinclude -Isrc/uci
LDLIBS = -pthread
ENGINE = src/engine/chess.c src/engine/eval.c src/engine/search.c
BOOK = src/uci/book_epd.c
CONFIG = src/uci/config.c

.PHONY: all clean test coverage

all: chessd

chessd: $(ENGINE) $(BOOK) $(CONFIG) src/uci/main.c
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) $^ -o $@ $(LDLIBS)

test_engine: $(ENGINE) $(BOOK) $(CONFIG) tests/test_engine.c
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) $^ -o $@ $(LDLIBS)

coverage:
	$(MAKE) chessd_coverage test_engine_coverage
	./test_engine_coverage
	printf 'uci\nisready\nposition startpos\ngo depth 1\nquit\n' | ./chessd_coverage | grep -q 'bestmove '

coverage_sources = $(ENGINE) $(BOOK) $(CONFIG)
coverage_engine_objects = $(patsubst %.c,build/coverage/%.o,$(coverage_sources))

build/coverage/%.o: %.c
	mkdir -p $(@D)
	$(CC) $(CPPFLAGS) -O0 -g $(WARNINGS) --coverage -c $< -o $@

test_engine_coverage: $(coverage_engine_objects) build/coverage/tests/test_engine.o
	$(CC) --coverage $^ -o $@ $(LDLIBS)

chessd_coverage: $(coverage_engine_objects) build/coverage/src/uci/main.o
	$(CC) --coverage $^ -o $@ $(LDLIBS)

test: chessd test_engine
	./test_engine
	printf 'uci\nisready\nposition startpos\ngo depth 1\nquit\n' | ./chessd | grep -q 'bestmove '

clean:
	rm -f chessd test_engine chessd_coverage test_engine_coverage
	rm -rf build/coverage
