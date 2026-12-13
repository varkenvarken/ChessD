CC ?= cc
CFLAGS ?= -O2 -g -march=native
WARNINGS = -std=c11 -Wall -Wextra -Wpedantic
CPPFLAGS = -D_POSIX_C_SOURCE=200809L -Iinclude -Isrc/uci
LDLIBS = -pthread
ENGINE = src/engine/chess.c src/engine/eval.c src/engine/search.c
BOOK = src/uci/book_epd.c
CONFIG = src/uci/config.c
GCOVR = gcovr
PERF ?= perf
PERF_DATA ?= build/perf.data
PROFILE_DEPTH ?= 7
PROFILE_CFLAGS ?= $(CFLAGS) -fno-omit-frame-pointer
BENCHMARK_DEPTH ?= 7
BENCHMARK_POSITIONS ?= scripts/benchmark_positions.fen
BENCHMARK_CSV ?= benchmarks/benchmarks.csv
CALLGRAPH_DEPTH ?= 7
CALLGRAPH_POSITIONS ?= scripts/benchmark_positions.fen
CALLGRAPH_COUNTS ?= build/callgraph-counts.csv
CALLGRAPH_OUTPUT ?= callgraph.md
CALLGRAPH_CFLAGS ?= $(CFLAGS) -fno-inline -fno-optimize-sibling-calls -finstrument-functions

.PHONY: all clean test coverage profile benchmark callgraph

all: build/chessd

build/chessd: $(ENGINE) $(BOOK) $(CONFIG) src/uci/main.c
	mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) $^ -o $@ $(LDLIBS)

build/test_engine: $(ENGINE) $(BOOK) $(CONFIG) tests/test_engine.c
	mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) $^ -o $@ $(LDLIBS)

build/test_uci_protocol: tests/test_uci_protocol.c build/chessd
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) $< -o $@

build/chessd_profile: $(ENGINE) $(BOOK) $(CONFIG) src/uci/main.c
	mkdir -p build
	$(CC) $(CPPFLAGS) $(PROFILE_CFLAGS) $(WARNINGS) $^ -o $@ $(LDLIBS)

build/callcount.o: scripts/callcount.c
	mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) -fno-instrument-functions -c $< -o $@

build/chessd_callgraph: $(ENGINE) $(BOOK) $(CONFIG) src/uci/main.c build/callcount.o
	mkdir -p build
	$(CC) $(CPPFLAGS) $(CALLGRAPH_CFLAGS) $(WARNINGS) $(ENGINE) $(BOOK) $(CONFIG) \
		src/uci/main.c build/callcount.o -o $@ $(LDLIBS) -no-pie

profile: build/chessd_profile
	./scripts/record_profile.sh "$(PERF)" "$<" "$(PERF_DATA)" "$(PROFILE_DEPTH)"

benchmark: build/chessd
	python3 scripts/run_benchmark.py --engine "$<" \
		--positions "$(BENCHMARK_POSITIONS)" --csv "$(BENCHMARK_CSV)" \
		--depth "$(BENCHMARK_DEPTH)"

callgraph: build/chessd_callgraph
	python3 scripts/run_callgraph.py --engine "$<" \
		--positions "$(CALLGRAPH_POSITIONS)" --depth "$(CALLGRAPH_DEPTH)" \
		--counts "$(CALLGRAPH_COUNTS)" --output "$(CALLGRAPH_OUTPUT)"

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
	python3 tests/test_benchmark.py
	python3 tests/test_rating.py
	python3 tests/test_callgraph.py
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
	rm -f build/chessd build/chessd_profile
