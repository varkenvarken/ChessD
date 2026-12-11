# ChessD

ChessD is a C11 UCI chess engine for 64-bit Linux. The source separates the
board/search core (`src/engine/`) from the protocol and opening-book I/O
(`src/uci/`). Squares use rank-major indexing: `a1` is bit/square 0 and `h8`
is 63.

## Build and tests

```sh
make
make test
```

The executable is `./chessd`. Build with GCC or Clang using the repository's
C11 warning flags. `make clean` removes generated binaries.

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
`isolated_pawn_penalty`, and `bishop_pair_bonus`. CLI evaluation flags take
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
  "bishop_pair_bonus": 30
}
JSON
./chessd --config engine.json --bishop-pair-bonus 40 \
  --doubled-pawn-penalty 14 --isolated-pawn-penalty 11
```

Piece values can also be overridden with `--pawn-value`, `--knight-value`,
`--bishop-value`, `--rook-value`, and `--queen-value`.

Search recognizes threefold repetitions from the supplied move history,
claimable fifty-move positions, stalemate, and insufficient material.
Evaluation is deterministic and currently combines material, doubled and
isolated pawn penalties, and the bishop-pair bonus. Search uses iterative
deepening, alpha-beta pruning, a transposition table, and reports a principal
variation in UCI `info` lines.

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
