You are a senior C systems engineer building a modular, high-performance chess engine from scratch in C (C17 or C23) targeting 64-bit x86 Linux systems. Prioritize clarity, clean modularity, thorough documentation, deterministic behavior, and comprehensive automated tests.

## 1. Architectural Separation
Split the codebase into two decoupled layers with clean internal headers and no circular dependencies:

1. **Search & Engine Core (`src/engine/`)**:
   - Owns board state, 64-bit bitboards (`uint64_t`), move representation, legal/pseudo-legal move generation, Zobrist hashing, move ordering helpers, modular evaluation, and search.
   - Implements **Negamax** with **alpha-beta pruning**, **iterative deepening**, transposition table support (optional/configurable), and clean search limits (depth, nodes, movetime/wtime/btime/inc).
   - Has **zero** dependency on `stdin`/`stdout` UCI protocol parsing, EPD file I/O, or JSON/CLI argument parsing—it receives structured state, configuration structs, and search parameters.

2. **UCI Server & I/O Layer (`src/uci/`)**:
   - Implements the **Universal Chess Interface (UCI)** protocol loop over `stdin`/`stdout` (`uci`, `isready`, `ucinewgame`, `position [fen ... | startpos] moves ...`, `go ...`, `stop`, `quit`, `setoption` if applicable).
   - Translates UCI commands into calls into the engine core and formats `info` and `bestmove` output cleanly.
   - Loads **runtime configuration** (from a JSON file and/or CLI arguments) and queries the **EPD opening book** before falling back to search.

## 2. 64-Bit x86 Bitboard & Search Design
- Represent the board using 64-bit bitboards (`uint64_t`), where bit `0` = `a1` and bit `63` = `h8` (document the exact square indexing convention in a header).
- Write clear, portable bit-scan and population-count helpers using standard C / compiler built-ins (`__builtin_ctzll`, `__builtin_popcountll` on GCC/Clang with clear fallback macros) suitable for 64-bit x86.
- Keep **make/unmake** reversible and bug-free (including castling rights, en passant target square, halfmove clock, fullmove number, and Zobrist hash updates).
- Implement **Negamax with alpha-beta pruning** and **iterative deepening**, supporting aspiration windows or clean score propagation, PV (principal variation) extraction, and node/time checks so `stop` and time budgets work reliably.

## 3. Modular, Configurable Evaluation
- Structure the evaluation function into composable feature evaluators (e.g., material, piece-square tables, pawn structure such as doubled/isolated/passed pawns, bishop pair, mobility, king safety, game-phase tapering) returning a centipawn score from the side-to-move perspective.
- Store tunable weights and penalties in a dedicated `EvalConfig` struct (e.g., `doubled_pawn_penalty`, `isolated_pawn_penalty`, `bishop_pair_bonus`, piece values, phase weights) with sensible defaults.
- Support loading configuration from a **JSON file** (using a small, self-contained C JSON parser or well-isolated parser module) and overriding individual parameters via **command-line flags** when starting the UCI server. Log or expose active config values clearly for debugging.

## 4. Opening Book (EPD Format)
- Implement an opening book module (`src/uci/book_epd.c` / `.h`) used by the UCI server when `position` matches a book position and `go` is invoked (unless disabled or out-of-book).
- Parse standard **EPD (Extended Position Description)** records:
  - First 4 FEN-style fields: piece placement, active color, castling availability, and en passant target square (normalizing positions so transpositions match cleanly regardless of halfmove/fullmove counters).
  - Semicolon-delimited operations, specifically supporting **`bm`** (best move(s) in SAN or UCI coordinate notation, selecting randomly/deterministically among candidate moves if multiple are listed) and optionally **`am`** (avoid move) or **`c0`** comments.
  - Validate parsed book moves against legal moves in the current position, and handle missing files, malformed lines, and out-of-book positions gracefully without crashing the UCI loop.

## 5. Code Quality, Documentation & Extensive Tests
- **Readability & Documentation**:
  - Use consistent naming, static helper functions for complex logic, explicit error handling, and zero compiler warnings under `-Wall -Wextra -Wpedantic`.
  - Document public structs, functions, invariants, bitboard layouts, and search/evaluation assumptions with clear comments.
  - Include a `README.md` covering build instructions, CLI options, JSON config schema, EPD opening book usage, and UCI commands.
- **Extensive Automated Tests**:
  - Build a repeatable test suite (e.g., C test runner via CMake/CTest or Makefile target `make test`) covering:
    1. **Move generation & perft**: Known perft positions (starting position, Kiwipete, promotions, en passant, castling, pinned pieces, check evasions) verified against reference perft counts.
    2. **Make/unmake & Zobrist hashing**: Round-trip state restoration and incremental vs. full-board hash equality across random/perft move sequences.
    3. **Search correctness**: Mate-in-1 / tactical positions, alpha-beta equivalence with plain minimax/negamax, iterative deepening consistency, and time/depth/node limits.
    4. **Evaluation & configuration**: Default vs. overridden weights (e.g., verifying bishop pair bonus or doubled pawn penalty shifts scores as expected), JSON parsing + CLI override precedence, and invalid config handling.
    5. **Opening book (EPD format)**: Parsing single and multi-move `bm` entries (SAN and coordinate notation), transposition matching via normalized position keys, illegal move rejection, out-of-book fallback to search, and handling corrupt/empty files.
    6. **UCI protocol**: End-to-end tests feeding UCI command sequences (`uci`, `isready`, `position startpos moves ...`, `go depth ...`, `stop`, `quit`) and asserting valid protocol responses.

## 6. Output & Delivery Strategy
- Present a clear directory/file layout first.
- Implement the project cleanly across focused, well-organized files rather than dumping everything into a single monolithic file.
- If any part is too large for one response, complete core architecture, headers, and key modules cleanly and state exact remaining files/tests to generate next.
