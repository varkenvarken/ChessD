# Engine speed improvement opportunities

This is a source-level performance review of `src/engine/` originally written
at commit `7692089`, with snapshots before and after the incremental
board-state and attack/evaluation changes. The original profile (before the
state update) captured about 95 seconds and 9K `cpu/cycles:P` samples on an
AMD Ryzen 7 7700X. A refreshed profile after the state update captured about
43.9 seconds and 4K samples, before attack/evaluation changes. The latest
`build/perf.data` was captured on 2026-12-12 after those changes and before
the occupancy-based ray implementation: about 38.4 seconds, 3K samples, and
no lost samples on the same CPU. The profile header does not record search
depth. These samples rank hot functions for their respective workloads; they
do not prove a speedup. Retest with repeatable perft and fixed-position or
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

Latest flat self-sample attribution, after attack/evaluation changes and before
occupancy-based rays:

| Symbol | Samples |
| --- | ---: |
| `slider_attacks_from` | 39.04% |
| `eval_position` | 29.56% |
| `chess_generate_legal` / `chess_make` | 5.12% / 4.96% |
| `piece_attacks_from` / `chess_attack_map` | 4.73% / 2.67% |
| `chess_square_attacked` | 1.83% |

## Profile-guided follow-ups

1. **Incrementally maintain derived board state (implemented; profiled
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

2. **Reduce make/unmake overhead in legal-move filtering.**
   [`chess_generate_legal`](../src/engine/chess.c#L589) still generates all
   pseudo-legal moves, makes each, tests check, and unmakes it. Its refreshed
   self-sample count was 4.67%, so check/pin masks remain a later candidate.
   Preserve special handling for en-passant discovered checks and king moves,
   and verify against the existing perft positions.

3. **Precompute and share attack data (implemented; profiled).**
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

4. **Precompute piece-square values (implemented; profiled).**
   [`eval_position`](../src/engine/eval.c#L162) reads both phase values from a
   table initialized once from [`piece_square_value`](../src/engine/eval.c#L53).
   Golden evaluation-score tests cover representative middlegame/endgame
   positions and both sides to move. The post-change depth-7, 32-position
   benchmark measured 1,254,077 average NPS, versus 1,136,836 before the attack
   and piece-square changes (about 10% faster; one run per version). A short
   follow-up profile had only 206 samples and attributed 39.62% to
   `slider_attacks_from`; use a longer profile before treating that as the
   next bottleneck.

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
   [`generate_pseudo`](../src/engine/chess.c#L573) visits every square and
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
