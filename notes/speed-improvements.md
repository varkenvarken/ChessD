# Engine speed improvement opportunities

This is a source-level performance review of `src/engine/` at commit `7692089`.
These are hypotheses for profiling and follow-up work; no performance change
or measured speedup is included here. Compare each change with repeatable
perft and fixed-position/fixed-node search measurements before keeping it.

## Highest-priority opportunities

1. **Avoid rebuilding every derived board field after every move.** Both
   [`chess_make`](../src/engine/chess.c#L221) and
   [`chess_unmake`](../src/engine/chess.c#L264) call
   [`chess_rebuild`](../src/engine/chess.c#L35), which scans all 64 squares to
   reconstruct bitboards and the Zobrist key. Legal generation and search
   invoke make/unmake at every node and for every candidate move. Update only
   the moving/captured/promoted pieces, castling/EP state, side, and affected
   hash keys incrementally, storing the prior derived state needed for exact
   unmake. This is likely the largest core hot-path reduction; preserve the
   current full rebuild as a debug oracle while validating.

2. **Reduce make/unmake overhead in legal-move filtering.**
   [`chess_generate_legal`](../src/engine/chess.c#L370) generates all
   pseudo-legal moves, makes each, rebuilds state, tests check, and unmakes it.
   Consider check/pin masks so ordinary pinned-piece and check-evasion
   filtering can reject/accept moves without speculative full state changes.
   Keep special handling for en-passant discovered checks and king moves, and
   verify against the existing perft positions.

3. **Use bitboard attack data for repeated attack and mobility work.**
   [`chess_square_attacked`](../src/engine/chess.c#L179) walks board rays for
   every query. [`king_safety_value`](../src/engine/eval.c#L126) invokes it
   repeatedly for adjacent squares per side and evaluation.
   [`mobility_count`](../src/engine/eval.c#L73) independently walks knight
   destinations and slider rays for each evaluated piece. Precomputed knight,
   king, and pawn attack masks plus occupancy-based slider attacks can share
   work between move generation, check detection, king safety, and mobility.
   Benchmark simple ray tables/masks before adopting magic bitboards or
   architecture-specific lookup schemes.

4. **Replace repeated square scans in evaluation with bitboard operations.**
   [`eval_position`](../src/engine/eval.c#L152) scans pawns file-by-file for
   doubled/isolated structure, and calls [`is_passed_pawn`](../src/engine/eval.c#L102)
   separately for every pawn. Use file/adjacent-file masks and forward
   fill/attack-span masks to identify isolated and passed pawns using a few
   bitwise operations. Cache or derive per-file pawn counts once per side
   during evaluation rather than rescanning the 64-square mailbox.

5. **Make time polling cheaper while preserving stop responsiveness.**
   [`negamax`](../src/engine/search.c#L65) calls
   [`search_stopped`](../src/engine/search.c#L18) on recursive entry and after
   child searches. That helper can call `clock_gettime` at every node. Check
   node limits exactly, but amortize wall-clock reads over a small node
   interval; continue checking the atomic stop flag often enough for `stop`
   to remain responsive. Measure both NPS and worst-case stop latency.

6. **Avoid quadratic repeated move-order scoring.** The move loop in
   [`negamax`](../src/engine/search.c#L65) selects the next move by scanning
   the remaining list, and recomputes `move_score` for both candidates on
   each comparison. Score once per move and use partial selection, or adopt
   staged ordering (TT move, good captures/promotions, killer/history moves,
   quiets, losing captures). This is especially relevant as move lists grow.

## Lower-risk / measure-first opportunities

7. **Iterate set bits instead of testing all 64 source squares.**
   [`generate_pseudo`](../src/engine/chess.c#L292) visits every square and
   filters by piece/color. Iterating the side's piece bitboards with
   `__builtin_ctzll` and clearing the low bit avoids empty-square checks.
   Retain the mailbox for cheap occupancy and piece lookups where it remains
   beneficial.

8. **Use compiler bit-operation intrinsics behind portable wrappers.**
   The evaluator and search already use `__builtin_ctzll`; define a small
   `ctz64_nonzero`/population-count interface with a documented nonzero
   precondition and compiler fallback. `__builtin_popcountll` is useful for
   material counts, pawn-file masks, and attack sets. On x86-64, BMI2 `PEXT`
   can index sliding-attack tables, but it should be runtime-dispatched or
   optional: compiling the whole engine with `-mbmi2` can make the binary
   fail on older CPUs, and PEXT performance varies by microarchitecture.
   Compare it with portable lookup tables/magic indexing on the supported
   target hardware before choosing.

9. **Reduce large board copies where they are on the search path.**
   `Board` includes a 512-entry history array
   ([`Board`](../include/chess.h#L19)). The principal-variation extraction in
   [`search_position`](../src/engine/search.c#L117) copies the whole board for
   each completed iteration, although only a temporary PV walk needs to be
   restored. Consider a lightweight position snapshot or a bounded local
   make/unmake stack for PV extraction. This is likely secondary to per-node
   move work, so profile it before changing the representation.

10. **Review transposition-table footprint and replacement policy.**
    The fixed table at [`search.c`](../src/engine/search.c#L7) uses
    `TTEntry` records with a 64-bit key and several `int` fields. Measure cache
    misses and TT hit rates before packing fields or changing to small
    multi-entry clusters. A generation/age policy may improve reuse across
    iterative searches, but replacement should favor useful depth and preserve
    key verification.

## Measurement plan

- Add a repeatable perft timing target and report nodes/second for the same
  FENs and depth, separately from correctness tests.
- For search, use a small fixed FEN set with fixed depth or node budgets; log
  nodes, elapsed time, NPS, and completed depth.
- Capture a baseline before changing data structures or enabling intrinsics.
  Run `make test` and sanitizer tests after each correctness-sensitive change.
- Keep generic C11 builds as the baseline. Add architecture-specific paths
  only when their dispatch and fallback can be tested independently.
