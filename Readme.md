# ChessD

[![Tests](https://github.com/varkenvarken/ChessD/actions/workflows/coverage.yml/badge.svg)](https://github.com/varkenvarken/ChessD/actions/workflows/coverage.yml)
![Coverage](https://img.shields.io/badge/coverage-86%25-brightgreen)

ChessD is a C11 UCI chess engine for 64-bit Linux. The source separates the
board/search core (`src/engine/`) from the protocol and opening-book I/O
(`src/uci/`). Squares use rank-major indexing: `a1` is bit/square 0 and `h8`
is 63.

## Build and tests

```sh
make
make test
make coverage
```

The executable is `./chessd`. Build with GCC or Clang using the repository's
C11 warning flags. `make coverage` records line coverage for the engine and
runs the same engine and UCI smoke tests. `make clean` removes generated
binaries and coverage artifacts.

To profile a fixed-depth start-position search with Linux `perf`, run
`make profile`. This builds an optimized, symbolized executable with frame
pointers and records samples in `build/perf.data`; inspect them with
`perf report -i build/perf.data`. Set `PROFILE_DEPTH` or `PERF_DATA` to
override the defaults.

Run the position-suite throughput benchmark with `make benchmark`. It searches
each position in `scripts/benchmark_postions.fen` to depth 7 by default and
appends the per-phase and overall nodes-per-second results to
`benchmarks/benchmarks.csv`. Override the depth with `BENCHMARK_DEPTH`.

Generate `callgraph.md` with `make callgraph`. This uses a separate
function-instrumented engine on the 32 positions in
`scripts/benchmark_positions.fen` at depth 7, and reports exact instrumented
call-edge counts in a Mermaid diagram and table. The instrumented build disables
inlining and sibling-call optimization to retain function boundaries; its
counts describe that build and workload, not production performance. Override
the depth (up to 7), positions, counts file, or output with `CALLGRAPH_DEPTH`,
`CALLGRAPH_POSITIONS`, `CALLGRAPH_COUNTS`, and `CALLGRAPH_OUTPUT`.

## UCI

Run `./chessd` and send standard UCI commands, for example:

```text
uci
isready
position startpos moves e2e4 e7e5
go depth 8
stop
quit
```

Supported search limits include `depth`, `nodes`, `movetime`, and side-to-move
clock/increment fields. Search executes in a worker thread so `stop` is handled
while a search is running.

## Configuration and opening book

An optional flat JSON object overrides these evaluation values: `pawn`,
`knight`, `bishop`, `rook`, `queen`, `doubled_pawn_penalty`,
`isolated_pawn_penalty`, `bishop_pair_bonus`, `passed_pawn_bonus`,
`mobility_weight`, `piece_square_weight`, and `king_safety_weight`.
Phase-dependent values can be tuned with `endgame_pawn`, `endgame_knight`,
`endgame_bishop`, `endgame_rook`, `endgame_queen`, and `phase_knight`,
`phase_bishop`, `phase_rook`, `phase_queen`. CLI evaluation flags take
precedence over JSON:

```sh
cat > engine.json <<'JSON'
{
  "pawn": 100,
  "knight": 320,
  "bishop": 330,
  "rook": 500,
  "queen": 900,
  "doubled_pawn_penalty": 12,
  "isolated_pawn_penalty": 10,
  "bishop_pair_bonus": 30,
  "passed_pawn_bonus": 2,
  "mobility_weight": 2,
  "piece_square_weight": 4,
  "king_safety_weight": 8
}
JSON
./chessd --config engine.json --bishop-pair-bonus 40 \
  --doubled-pawn-penalty 14 --isolated-pawn-penalty 11 \
  --passed-pawn-bonus 3 --mobility-weight 2
```

Piece values can also be overridden with `--pawn-value`, `--knight-value`,
`--bishop-value`, `--rook-value`, and `--queen-value`.
Corresponding `--endgame-*-value` options adjust phase-specific material,
and `--piece-square-weight`, `--passed-pawn-bonus`, `--mobility-weight`, and
`--king-safety-weight` tune the positional features. Phase contributions can
be adjusted with `--phase-knight`, `--phase-bishop`, `--phase-rook`, and
`--phase-queen`.

Search recognizes threefold repetitions from the supplied move history,
claimable fifty-move positions, stalemate, and insufficient material.
Evaluation is deterministic and combines phase-tapered material and piece-
square terms with pawn structure, passed pawns, bishop pair, piece mobility,
and king safety. Search uses iterative deepening, alpha-beta pruning, a
transposition table, and reports a principal variation in UCI `info` lines.

The EPD book can be supplied with `--book openings.epd`, or at runtime with
`setoption name BookFile value openings.epd`. Records are matched by the first
four FEN fields; legal candidates from `bm` may use coordinate notation or
standard algebraic notation. The first legal book candidate is selected.
Missing or unmatched books fall back to search.

## Layout

```text
include/                 public board, evaluation, and search interfaces
src/engine/              board, legal move generation, evaluation, search
src/uci/                 UCI server and EPD book reader
tests/                   deterministic engine regression tests
```
