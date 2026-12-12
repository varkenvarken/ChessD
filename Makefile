CC ?= cc
CFLAGS ?= -O2 -g
WARNINGS = -std=c11 -Wall -Wextra -Wpedantic
CPPFLAGS = -D_POSIX_C_SOURCE=200809L -Iinclude -Isrc/uci
LDLIBS = -pthread
ENGINE = src/engine/chess.c src/engine/eval.c src/engine/search.c
BOOK = src/uci/book_epd.c
CONFIG = src/uci/config.c
GCOVR = gcovr
PERF ?= perf
PERF_DATA ?= build/perf.data
BENCHMARK_DEPTH ?= 7
BENCHMARK_CFLAGS ?= $(CFLAGS) -fno-omit-frame-pointer

.PHONY: all clean test coverage benchmark

all: build/chessd

build/chessd: $(ENGINE) $(BOOK) $(CONFIG) src/uci/main.c
	mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) $^ -o $@ $(LDLIBS)

build/test_engine: $(ENGINE) $(BOOK) $(CONFIG) tests/test_engine.c
	mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) $^ -o $@ $(LDLIBS)

build/test_uci_protocol: tests/test_uci_protocol.c build/chessd
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) $< -o $@

build/chessd_benchmark: $(ENGINE) $(BOOK) $(CONFIG) src/uci/main.c
	mkdir -p build
	$(CC) $(CPPFLAGS) $(BENCHMARK_CFLAGS) $(WARNINGS) $^ -o $@ $(LDLIBS)

benchmark: build/chessd_benchmark
	./scripts/record_perf_benchmark.sh "$(PERF)" "$<" "$(PERF_DATA)" "$(BENCHMARK_DEPTH)"

coverage:
	$(MAKE) build/chessd_coverage build/test_engine_coverage
	./build/test_engine_coverage
	printf 'uci\nisready\nposition startpos\ngo depth 1\nquit\n' | ./build/chessd_coverage | grep -q 'bestmove '
	mkdir -p gcovr
	$(GCOVR) --html-details gcovr/index.html

coverage_sources = $(ENGINE) $(BOOK) $(CONFIG)
coverage_engine_objects = $(patsubst %.c,build/coverage/%.o,$(coverage_sources))

build/coverage/%.o: %.c
	mkdir -p $(@D)
	$(CC) $(CPPFLAGS) -O0 -g $(WARNINGS) --coverage -c $< -o $@

build/test_engine_coverage: $(coverage_engine_objects) build/coverage/tests/test_engine.o
	mkdir -p build
	$(CC) --coverage $^ -o $@ $(LDLIBS)

build/chessd_coverage: $(coverage_engine_objects) build/coverage/src/uci/main.o
	mkdir -p build
	$(CC) --coverage $^ -o $@ $(LDLIBS)

test: build/chessd build/test_engine build/test_uci_protocol
	./build/test_engine
	./build/test_uci_protocol
	printf 'uci\nisready\nposition startpos\ngo depth 1\nquit\n' | ./build/chessd | grep -q 'bestmove '

ROUNDS ?= 500
TIMECONTROL ?= 40/10
REFERENCE_ELO ?= 1550
STOCKFISH ?= /usr/games/stockfish
CUTECHESS_CLI ?= /cutechess/build/cutechess-cli

reference:
	ROUNDS=$(ROUNDS) TIMECONTROL="$(TIMECONTROL)" \
		REFERENCE_ELO=$(REFERENCE_ELO) STOCKFISH="$(STOCKFISH)" \
		CUTECHESS_CLI="$(CUTECHESS_CLI)" \
		./scripts/run_tournament.sh reference

clean:
	rm -f build/chessd_coverage build/test_engine build/test_engine_coverage build/test_uci_protocol
	rm -rf build/coverage/*
	rm -rf gcovr/*

realclean: clean
	rm -f build/chessd build/chessd_benchmark
