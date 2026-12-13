# Engine speed improvement opportunities

This is a source-level performance review of `src/engine/` originally written
at commit `7692089`, with snapshots before and after the incremental
board-state and attack/evaluation changes. The original profile (before the
state update) captured about 95 seconds and 9K `cpu/cycles:P` samples on an
AMD Ryzen 7 7700X. A refreshed profile after the state update captured about
43.9 seconds and 4K samples, before attack/evaluation changes. The latest
`build/perf.data` was captured on 2026-12-13 after the portable
occupancy-based ray implementation: 129.878 seconds and 12K samples, with no
lost samples on the same AMD Ryzen 7 7700X. The profile header does not record
search depth. These samples rank hot functions for their respective workloads;
they do not prove a speedup. Retest with repeatable perft and fixed-position or
fixed-node searches before keeping optimizations.

Original flat self-sample attribution, before incremental board-state updates:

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

First refreshed flat self-sample attribution, after incremental board-state
updates and before attack/evaluation changes:

| Symbol | Samples | Notes |
| --- | ---: | --- |
| `eval_position` | 45.19% | Evaluation; call chains attribute about 13.45% to `mobility_count`. |
| `chess_square_attacked` | 29.31% | About 12.17% of total samples were in the king-safety evaluation path. |
| `piece_square_value` | 8.62% | Recomputed for each piece in both score phases. |
| `chess_generate_legal` | 4.67% | Self samples. |
| `chess_make` / `chess_unmake` | 3.70% / 1.59% | Incremental state maintenance. |
| `search_stopped` | 0.25% | Still not a priority. |

Flat self-sample attribution in the latest profile:

| Symbol | Samples |
| --- | ---: |
| `eval_position` | 32.07% |
| `slider_attacks_from` | 31.70% |
| `chess_generate_legal` | 5.62% |
| `chess_make` | 5.57% |
| `piece_attacks_from` | 4.97% |
| `negamax` | 4.47% |
| `chess_attack_map` | 3.87% |
| `set_hashed_piece` | 2.85% |
| `chess_square_attacked` | 2.26% |
| `__popcountdi2` | 1.90% |
| `chess_unmake` | 1.86% |

The latest call graph makes the priority clearer: `eval_position` has 63.83%
inclusive samples, with `slider_attacks_from` at 46.34%, `chess_generate_legal`
at 25.46%, and `chess_make` at 16.67%. `eval_position` therefore includes much
of the ray cost from mobility and king safety, while separate slider calls show
that attack generation is still a major standalone cost.

## Profile-guided follow-ups

## Implemented 2026-12-13: lookup, evaluator, and move-generation steps

The following changes were implemented and benchmarked one at a time using
`make benchmark BENCHMARK_DEPTH=7` on the 32-position fixed-depth suite. The
baseline in this sequence was the current pre-change build, measured before
the first edit.

| Step | Phase NPS: opening | middlegame | endgame | Average | Average change |
| --- | ---: | ---: | ---: | ---: | ---: |
| Baseline (portable rays) | 1,483,906 | 1,591,385 | 1,651,739 | 1,516,140 | - |
| 1. Sliding-attack lookup tables | 1,989,356 | 2,111,531 | 1,744,381 | 2,025,956 | +33.6% |
| 2. Reusable friendly occupancy / pawn bitboards | 2,136,149 | 2,267,344 | 1,721,230 | 2,175,306 | +7.4% from step 1 |
| 3. Bitboard source iteration / slider move generation | 2,216,786 | 2,336,077 | 1,836,992 | 2,256,854 | +3.8% from step 2 |

The cumulative measured average gain was 48.9% over the pre-change baseline.
These are repeat runs on one machine and should be treated as speed evidence,
not tournament Elo evidence. `make test` passed after each implementation step,
including the existing complete ray/blocker subset, perft, make/unmake,
deterministic benchmark, and UCI protocol coverage.

Implementation details:

- Sliding attacks now use precomputed bishop and rook blocker-subset tables.
  BMI2 `PEXT` is selected on supported CPUs; the C11 fallback compresses the
  relevant occupancy mask to the same table index.
- Evaluation caches each side's friendly piece occupancy once per leaf and
  uses pawn bitboards for doubled/isolated-file counts. Passed-pawn work is
  skipped when the configured bonus is zero.
- Pseudo-legal source iteration visits the side's occupied piece bitboards in
  board-square order instead of scanning all 64 squares. Slider move
  destinations come directly from the precomputed attack tables and are filtered
  against friendly occupancy.

The latest profile changes the top priority ranking:

1. **Use a faster sliding-attack lookup for the current ray bottleneck.**
   `slider_attacks_from` is 31.70% of flat samples and 46.34% inclusive. The
   portable ray implementation is correct, but its eight-ray loop and
   nearest-blocker logic should now be compared against a precomputed
   fixed-size lookup or magic indexing. Keep the portable ray path as fallback
   and test every blocker subset plus fixed-position throughput before
   enabling an architecture-specific implementation. A 3.87% flat sample cost
   for `chess_attack_map` and 4.97% for `piece_attacks_from` make duplicate
   attack generation another reason to benchmark lookup alternatives together,
   not as isolated microbenchmarks.

2. **Reduce repeated evaluator work rather than chase low-level ray details
   first.** `eval_position` is 32.07% flat and 63.83% inclusive. Its mobility
   loop calls slider attacks repeatedly, and king-safety code separately builds
   white/black attack maps. Preserve the evaluation scores while reducing
   redundant occupancy, friendly-piece, and attack-map calculations. The first
   candidates are a reusable attack map for the evaluator, a cached friendly
   occupancy set, and avoiding passed-pawn or mobility work when the relevant
   weight is zero. Profile fixed positions after each change; one combined
   semantic-preserving change is preferable to several unmeasured variants.

3. **Attack make/unmake and legal-move filtering next.** `chess_generate_legal`
   is 5.62% flat and 25.46% inclusive, while `chess_make` and `set_hashed_piece`
   are 5.57% and 2.85%. Preserve `make`/`unmake` state restoration and verify
   published perft counts. The main candidates are faster check/pin filtering,
   source-piece bitboard iteration for pseudo-legal generation, and avoiding
   repeated Zobrist/hash work on moves that do not change relevant state.
   These changes should follow the ray/evaluator work unless a controlled
   benchmark shows a larger benefit.

4. **Do not treat the latest ray or evaluation rework as an Elo win.** The
   recorded tournament run against Stockfish 1635 showed no significant Elo
   difference after the rework. Therefore, this update ranks implementation
   candidates by profile evidence, not expected strength. Any optimization
   should pass perft, state restoration, deterministic fixed-position search,
   and a repeatable benchmark before it is retained.

5. **Incrementally maintain derived board state (implemented; profiled
   bottleneck).** [`chess_make`](../src/engine/chess.c#L376) and
   [`chess_unmake`](../src/engine/chess.c#L427) now update piece bitboards for
   only the changed squares; make also updates
   piece, side, castling, and en-passant Zobrist keys incrementally, while
   unmake restores the saved hash. The previous full rebuild in
   [`chess_recompute_derived_state`](../src/engine/chess.c#L128) accounted for
   50.97% of baseline sampled cycles and remains available as a test oracle.
   The depth-7, 32-position suite measured 1,136,836 average NPS after the
   change, versus 473,109 in the saved pre-change run (about 2.4x). This is one
   run per version, so repeat measurements before treating the ratio as
   definitive. Regression checks compare incremental bitboards/hash against
   the full rebuild and verify exact unmake restoration for captures,
   en-passant, castling, promotions, and pawn double moves.

6. **Reduce make/unmake overhead in legal-move filtering.**
   [`chess_generate_legal`](../src/engine/chess.c#L589) still generates all
   pseudo-legal moves, makes each, tests check, and unmakes it. Its refreshed
   self-sample count was 4.67%, so check/pin masks remain a later candidate.
   Preserve special handling for en-passant discovered checks and king moves,
   and verify against the existing perft positions.

7. **Precompute and share attack data (implemented; profiled).**
   [`chess_piece_attacks`](../src/engine/chess.c#L332) and
   [`chess_attack_map`](../src/engine/chess.c#L339) share precomputed pawn,
   knight, king, and directional-ray masks. `Board.occupied` is maintained
   alongside piece bitboards, and [`slider_attacks_from`](../src/engine/chess.c#L299)
   now finds the nearest blocker with a bit scan instead of walking mailbox
   squares. Legal attack queries in
   [`chess_square_attacked`](../src/engine/chess.c#L353), mobility, and king
   safety reuse this path. Tests compare all blocker subsets along every ray
   against the previous mailbox algorithm, and retain attack-map, perft, and
   make/unmake checks. The depth-7, 32-position benchmark measured 1,501,135
   average NPS, versus 1,254,077 before this ray change (about 19.7% faster;
   one run per version). A depth-8 follow-up profile captured 3,373 samples
   over 33.9 seconds, with `slider_attacks_from` at 32.44% and `eval_position`
   at 33.56%. The earlier profile's search depth is unavailable, so those
   percentages are not a controlled before/after comparison. If slider rays
   remain the next target, compare a magic-bitboard lookup path against this
   portable implementation before considering a BMI2-specific path.

8. **Precompute piece-square values (implemented; profiled).**
   [`eval_position`](../src/engine/eval.c#L162) reads both phase values from a
   table initialized once from [`piece_square_value`](../src/engine/eval.c#L53).
   Golden evaluation-score tests cover representative middlegame/endgame
   positions and both sides to move. The post-change depth-7, 32-position
   benchmark measured 1,254,077 average NPS, versus 1,136,836 before the attack
   and piece-square changes (about 10% faster; one run per version). A short
   follow-up profile had only 206 samples and attributed 39.62% to
   `slider_attacks_from`; use a longer profile before treating that as the
   next bottleneck.

9. **Defer time-polling changes unless another workload justifies them.**
   [`negamax`](../src/engine/search.c#L82) checks `search_stopped` on recursive
   entry and after child searches, but it accounts for only 0.14% of sampled
   cycles here. Amortizing `clock_gettime` calls is unlikely to move this
   profile meaningfully; preserve stop responsiveness and revisit only if a
   timed-search profile identifies polling as a bottleneck.

10. **Avoid quadratic repeated move-order scoring.** The move loop in
   [`negamax`](../src/engine/search.c#L82) selects the next move by scanning
   the remaining list, and recomputes `move_score` for both candidates on
   each comparison. Score once per move and use partial selection, or adopt
   staged ordering (TT move, good captures/promotions, killer/history moves,
   quiets, losing captures). The current profile does not identify this loop
   as a top self-time hotspot, so measure before prioritizing it.

## Lower-risk / measure-first opportunities

11. **Iterate set bits instead of testing all 64 source squares.**
   [`generate_pseudo`](../src/engine/chess.c#L573) visits every square and
   filters by piece/color. Iterating the side's piece bitboards with
   `__builtin_ctzll` and clearing the low bit avoids empty-square checks.
   Retain the mailbox for cheap occupancy and piece lookups where it remains
   beneficial.

12. **Use compiler bit-operation intrinsics behind portable wrappers.**
   The evaluator and search already use `__builtin_ctzll`; define a small
   `ctz64_nonzero`/population-count interface with a documented nonzero
   precondition and compiler fallback. `__builtin_popcountll` is useful for
   material counts, pawn-file masks, and attack sets. On x86-64, BMI2 `PEXT`
   can index sliding-attack tables, but it should be runtime-dispatched or
   optional: compiling the whole engine with `-mbmi2` can make the binary
   fail on older CPUs, and PEXT performance varies by microarchitecture.
   Compare it with portable lookup tables/magic indexing on the supported
   target hardware before choosing.

13. **Reduce large board copies where they are on the search path.**
   `Board` includes a 512-entry history array
   ([`Board`](../include/chess.h#L14)). The principal-variation extraction in
   [`search_position`](../src/engine/search.c#L139) copies the whole board for
   each completed iteration, although only a temporary PV walk needs to be
   restored. Consider a lightweight position snapshot or a bounded local
   make/unmake stack for PV extraction. This is likely secondary to per-node
   move work, so profile it before changing the representation.

14. **Review transposition-table footprint and replacement policy.**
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
