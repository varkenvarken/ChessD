# Engine speed improvement opportunities

This is a source-level performance review of `src/engine/` originally written
at commit `7692089`, updated against source at `8ce76f4` and measurements in
`build/perf.data`. The profile contains about 95 seconds of sampling, 9K
`cpu/cycles:P` samples with no lost samples, on an AMD Ryzen 7 7700X. Assuming
the default `make profile` target was used, it represents a start-position
search to depth 7. This profile predates the incremental board-state update
described below. The data ranks hot functions for that workload; it does not
prove a speedup for any proposed change. Retest with repeatable perft and
fixed-position/fixed-node searches before keeping optimizations.

Flat self-sample attribution from `perf report --no-children --call-graph
none`:

| Symbol | Samples | Notes |
| --- | ---: | --- |
| `chess_recompute_derived_state.part.0` | 50.97% | Rebuilds piece bitboards and hash by scanning the board. |
| `eval_position` | 22.87% | Evaluation; call chains attribute about 7.56% to `mobility_count`. |
| `chess_square_attacked` | 15.90% | Called from move legality and king-safety evaluation. |
| `piece_square_value` | 3.80% | Inlined evaluation feature. |
| `chess_generate_legal` | 2.07% | Self samples exclude much of its make/unmake work. |
| `chess_make` / `chess_unmake` | 1.81% / 0.41% | Much of their cost is attributed to the derived-state rebuild. |
| `negamax` / `search_stopped` | 1.70% / 0.14% | Stop polling is not a priority in this profile. |

These are sampled instruction attributions, not wall-time shares; functions
may be inlined, and call-graph inclusive percentages must not be added to the
flat percentages. In particular, the low direct `chess_make` and
`chess_generate_legal` figures do not discount the rebuild cost attributed to
the inlined helper.

## Profile-guided follow-ups

1. **Incrementally maintain derived board state (implemented; profiled
   bottleneck).** [`chess_make`](../src/engine/chess.c#L263) and
   [`chess_unmake`](../src/engine/chess.c#L314) now update piece bitboards for
   only the changed squares; make also updates
   piece, side, castling, and en-passant Zobrist keys incrementally, while
   unmake restores the saved hash. The previous full rebuild in
   [`chess_recompute_derived_state`](../src/engine/chess.c#L57) accounted for
   50.97% of baseline sampled cycles and remains available as a test oracle.
   The depth-7, 32-position suite measured 1,136,836 average NPS after the
   change, versus 473,109 in the saved pre-change run (about 2.4x). This is one
   run per version, so repeat measurements before treating the ratio as
   definitive. Regression checks compare incremental bitboards/hash against
   the full rebuild and verify exact unmake restoration for captures,
   en-passant, castling, promotions, and pawn double moves.

2. **Reduce make/unmake overhead in legal-move filtering.**
   [`chess_generate_legal`](../src/engine/chess.c#L476) generates all
   pseudo-legal moves, makes each, tests check, and unmakes it. The generator's
   low self-sample count (2.07%) hides the dominant rebuild cost above.
   After incremental state updates, consider check/pin masks to avoid
   speculative make/unmake for ordinary pinned-piece and check-evasion cases.
   Keep special handling for en-passant discovered checks and king moves, and
   verify against the existing perft positions.

3. **Use bitboard attack data for repeated attack and mobility work
   (profiled).** [`chess_square_attacked`](../src/engine/chess.c#L222) walks
   board rays for every query and accounts for 15.90% of sampled cycles.
   Call chains show it used both by legal-move checks and by
   [`king_safety_value`](../src/engine/eval.c#L126). Meanwhile,
   [`mobility_count`](../src/engine/eval.c#L73) accounts for about 7.56% of
   attributed samples inside evaluation. Precomputed knight, king, and pawn
   masks plus occupancy-based slider attacks could share work between move
   generation, check detection, king safety, and mobility. Benchmark simple
   masks/tables before adopting magic bitboards or architecture-specific
   lookup schemes.

4. **Share bitboard work within evaluation (profiled).**
   [`eval_position`](../src/engine/eval.c#L152) accounts for 22.87% of flat
   samples, with `mobility_count` the largest named inlined helper at about
   7.56%. Reuse attack sets when computing mobility and king safety rather than
   tracing destinations independently for each piece/query. File masks and
   per-file pawn counts can also replace the repeated mailbox scans for
   doubled/isolated pawns; however, the profile does not isolate those loops
   as a major cost. `is_passed_pawn` is only about 0.51% in the call graph, so
   optimize it after the measured mobility/attack work, not in isolation.

5. **Defer time-polling changes unless another workload justifies them.**
   [`negamax`](../src/engine/search.c#L82) checks `search_stopped` on recursive
   entry and after child searches, but it accounts for only 0.14% of sampled
   cycles here. Amortizing `clock_gettime` calls is unlikely to move this
   profile meaningfully; preserve stop responsiveness and revisit only if a
   timed-search profile identifies polling as a bottleneck.

6. **Avoid quadratic repeated move-order scoring.** The move loop in
   [`negamax`](../src/engine/search.c#L82) selects the next move by scanning
   the remaining list, and recomputes `move_score` for both candidates on
   each comparison. Score once per move and use partial selection, or adopt
   staged ordering (TT move, good captures/promotions, killer/history moves,
   quiets, losing captures). The current profile does not identify this loop
   as a top self-time hotspot, so measure before prioritizing it.

## Lower-risk / measure-first opportunities

7. **Iterate set bits instead of testing all 64 source squares.**
   [`generate_pseudo`](../src/engine/chess.c#L460) visits every square and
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
   ([`Board`](../include/chess.h#L14)). The principal-variation extraction in
   [`search_position`](../src/engine/search.c#L139) copies the whole board for
   each completed iteration, although only a temporary PV walk needs to be
   restored. Consider a lightweight position snapshot or a bounded local
   make/unmake stack for PV extraction. This is likely secondary to per-node
   move work, so profile it before changing the representation.

10. **Review transposition-table footprint and replacement policy.**
    The fixed table at [`search.c`](../src/engine/search.c#L21) uses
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
