# Engine speed improvement opportunities

This is a source-level performance review of `src/engine/` originally written
at commit `7692089`, with snapshots before and after the incremental
board-state and attack/evaluation changes. The original profile (before the
state update) captured about 95 seconds and 9K `cpu/cycles:P` samples on an
AMD Ryzen 7 7700X. A refreshed profile after the state update captured about
43.9 seconds and 4K samples, before attack/evaluation changes. The latest
`build/perf.data` was captured on 2026-12-13 at 13:28: 86.610 seconds and 8K
`cpu/cycles:P` samples, with no lost samples on the same CPU. The profile
header does not record search depth. These samples rank hot functions for
their respective workloads; they do not prove a speedup. Retest with
repeatable perft and fixed-position or fixed-node searches before keeping
optimizations.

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

Flat self-sample attribution in the previous profile, captured before the
sliding-attack lookup, evaluator, and move-generation optimizations:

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

The previous call graph attributed 63.83% inclusive samples to `eval_position`,
46.34% to `slider_attacks_from`, 25.46% to `chess_generate_legal`, and 16.67%
to `chess_make`. The new profile below reflects the lookup, evaluator, and
move-generation optimizations added since that capture.

## Sequential optimization benchmarks

### Implemented 2026-12-13: lookup, evaluator, and move-generation steps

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

## Latest profile: 2026-12-13 13:28

| Symbol | Self samples | Inclusive samples |
| --- | ---: | ---: |
| `eval_position` | 38.21% | 60.40% |
| `chess_generate_legal` | 5.50% | 25.00% |
| `chess_make` | 8.52% | 19.61% |
| `slider_attacks_from` | 8.87% | 16.85% |
| `__popcountdi2` | 4.76% | 15.09% |
| `chess_attack_map` | 4.78% | 11.12% |
| `piece_attacks_from` | 7.12% | 9.85% |
| `set_hashed_piece` | 4.52% | 9.81% |
| `chess_square_attacked` | 3.14% | 9.57% |
| `chess_unmake` | 2.39% | 3.60% |
| `search_stopped` | 0.51% | 1.01% |

These are sample percentages, not wall-time shares; inclusive rows overlap and
must not be added. In particular, evaluator inclusive samples include its
callees. The profile has no lost samples, but its depth/workload parameters are
not recorded in the header, so duration and percentages are not a controlled
before/after benchmark.

1. **Continue reducing evaluator work while preserving scores.**
   `eval_position` is 38.21% self and 60.40% inclusive; `chess_attack_map` and
   `piece_attacks_from` are also prominent callees. Passed-pawn detection
   contributes about 4.24% inclusive samples in the call graph. Candidates
   include replacing repeated mailbox scans in `is_passed_pawn` with exact
   pawn-bitboard span tests, and reducing repeated per-piece attack work in
   mobility and king-safety evaluation. Preserve golden evaluation scores and
   profile by position type, since quiet openings and sparse endings exercise
   different evaluator paths.

2. **Optimize population count as a focused evaluator improvement.**
   `__popcountdi2` accounts for 4.76% self and 15.09% inclusive samples.
   Annotation shows the software bit-twiddling implementation instead of a
   hardware `POPCNT` instruction. The Ryzen 7 7700X supports hardware
   population count, so compare a runtime-dispatched `POPCNT` helper against
   the portable fallback. Avoid compiling the entire generic binary with
   `-mpopcnt` unless the supported CPU baseline is intentionally narrowed.
   Test the fallback and hardware paths, then benchmark fixed positions.

3. **Optimize legal filtering and make/unmake next.** `chess_generate_legal`
   is 25.00% inclusive and `chess_make` is 19.61%; `set_hashed_piece` and
   `chess_unmake` remain measurable. Source-piece bitboard iteration and
   table-based slider move generation are already implemented, so the next
   candidate is check/pin-aware legality filtering that avoids making every
   pseudo-legal move. Preserve king, en-passant, and discovered-check behavior;
   verify published perft counts and exact make/unmake restoration.

4. **Keep the slider lookup, but measure its dispatch overhead.**
   Sliding attacks have dropped from 31.70% self in the pre-lookup profile to
   8.87% self here, so replacing the lookup tables wholesale is no longer the
   first priority. `slider_attacks_from` still costs 16.85% inclusive. Its
   current BMI2 path checks CPU support on each call; resolve that dispatch
   once, then compare against the existing implementation on the supported
   CPU. Retain the portable fallback and blocker-subset tests.

5. **Keep move-order scoring as a secondary search candidate.** The move loop
   still scores candidate moves repeatedly; the profile attributes about
   3.24% inclusive samples to `move_score`. Precompute scores once per node or
   use staged ordering after the higher-cost work above. Compare fixed node
   counts as well as NPS, since better ordering can change node counts.

## Previously implemented optimizations

- Incremental board-state and Zobrist updates removed the old full rebuild,
  which had accounted for about 50.97% of the original profile. Regression
  checks compare incremental state with the full rebuild and verify unmake
  restoration for captures, en-passant, castling, promotions, and pawn doubles.
- Sliding-attack lookup tables, evaluation occupancy/pawn-bitboard reuse,
  precomputed piece-square values, and bitboard move-source iteration are now
  implemented. The sequential depth-7 benchmark results are recorded above.
  Attack blocker-subset, evaluation-score, perft, and state-restoration tests
  cover the relevant behavior.

## Lower-priority opportunities and measurement plan

- `search_stopped` is only 0.51% self samples; preserve stop responsiveness
  rather than optimizing time polling.
- Board copies during PV extraction and transposition-table footprint are not
  identified as hotspots here. Measure them before changing representation or
  replacement policy.
- After each optimization, run `make test` and repeat the same depth-7 fixed
  position suite several times. Record nodes, elapsed time, NPS, and completed
  depth; keep correctness/perft and tournament strength results separate.
- Keep generic C11 as the baseline and test architecture-specific paths against
  portable fallbacks. In particular, benchmark hardware `POPCNT` dispatch and
  BMI2 lookup dispatch independently before retaining either change.
