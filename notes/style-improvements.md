# Engine style and maintenance review

This is a follow-up review of `src/engine/` at commit `84b23a1`. The points
below are suggestions, not changes made to the engine. Links point to the
relevant source lines on GitHub.

## Suggested improvements

1. **Prefer descriptive names where a value's role is not obvious.** The
   engine uses short identifiers such as `c`, `p`, `s`, `f`, `r`, `df`, `dr`,
   `m`, and `pc` throughout the board and move-generation code. They are
   conventional in small chess loops, but nested loops make it easy to confuse
   file/rank, source/destination, color/piece, and direction. Consider names
   such as `color`, `piece_type`, `square`, `file`, `rank`, `file_delta`,
   `rank_delta`, and `candidate`. Start with
   [`init_zobrist`](../src/engine/chess.c#L20),
   [`chess_square_attacked`](../src/engine/chess.c#L179),
   [`generate_pseudo`](../src/engine/chess.c#L292),
   [`chess_generate_legal`](../src/engine/chess.c#L370), and
   [`eval_position`](../src/engine/eval.c#L152).

2. **Break dense move-generation logic into named helpers.** Several
   `chess.c` statements combine declarations, branches, and mutations on one
   line, while `generate_pseudo` handles pawn moves, leapers, sliders, and
   castling in one large function. Splitting pawn, leaper, slider, and castling
   generation into focused helpers would make rule preconditions easier to
   inspect and regression-test. Apply the same formatting consistently to
   `chess_make`, `chess_unmake`, `chess_parse_uci_move`, and `chess_perft`.
   See [`generate_pseudo`](../src/engine/chess.c#L292),
   [`chess_make`](../src/engine/chess.c#L221), and
   [`chess_unmake`](../src/engine/chess.c#L264).

3. **Remove redundant expressions and clarify piece-specific paths.**
   `generate_pseudo` sets `count` with `type == PIECE_KNIGHT ? 8 : 8`, which
   obscures that both leaper tables contain eight entries. Use a single bound,
   or separate the knight/king loops if that clarifies the different
   displacement tables. The surrounding branch can also use named helpers
   rather than carrying conditions for unrelated piece types.
   See [`generate_pseudo`](../src/engine/chess.c#L292).

4. **Make derived-state ownership and recomputation explicit.** `Board`
   exposes both `squares` and `pieces` bitboards plus `hash`; callers can
   mutate one representation without updating the others. `chess_rebuild`
   repairs the bitboards/hash, but its name does not make clear which fields it
   overwrites or that it must follow direct square edits. Consider documenting
   the authoritative representation and renaming it to something explicit
   such as `chess_recompute_derived_state`, or hide board internals behind
   accessors if the API grows. See [`Board`](../include/chess.h#L19),
   [`chess_rebuild`](../src/engine/chess.c#L35),
   [`chess_make`](../src/engine/chess.c#L221), and
   [`chess_unmake`](../src/engine/chess.c#L264).

5. **Replace search-wide mutable globals with a search context.** The
   transposition table, node counters, limits, stop flag, and active
   evaluation configuration are file-scope mutable state. This makes
   `search_position` non-reentrant and prevents safe concurrent searches or
   isolated independent instances. A `SearchContext` passed through
   `negamax` would make ownership, test setup, and future threading explicit.
   See the file-scope state at
   [`search.c`](../src/engine/search.c#L6) and
   [`search_position`](../src/engine/search.c#L117).

6. **Give output-buffer truncation an explicit contract.** `chess_write_fen`
   accepts a capacity but returns `void`; when output is truncated it can
   advance `used` based on a positive `snprintf` return even if that return
   describes a length larger than the available buffer. Later
   `capacity - used` can underflow. Return success/required length and stop
   appending once the buffer is full, or define and enforce a minimum-capacity
   contract in the function itself. See
   [`chess_write_fen`](../src/engine/chess.c#L147) and its declaration in
   [`chess.h`](../include/chess.h#L48).

7. **Centralize compiler-specific bit operations.** `eval_position`,
   `king_square`, and insufficient-material detection call
   `__builtin_ctzll` directly. Keeping compiler built-ins behind a small,
   documented bit-scan helper would make the portability policy explicit and
   provide a single place for zero-input preconditions and any fallback.
   See [`eval_position`](../src/engine/eval.c#L152),
   [`king_square`](../src/engine/eval.c#L116), and
   [`insufficient_material`](../src/engine/search.c#L36).

8. **Document non-obvious search invariants at their data structures.** The
   transposition-table `bound` values are stored as unlabelled integers, and
   `TTEntry` is compressed into a single-line declaration. Named bound
   constants or an enum, plus a short comment describing exact/lower/upper
   bound semantics, would make TT reads and writes substantially easier to
   review. The same applies to the TT key replacement policy.
   See [`TTEntry`](../src/engine/search.c#L6) and
   [`negamax`](../src/engine/search.c#L65).

## Follow-up order

The highest maintenance value is to clarify `Board` invariants and make
`chess_write_fen` truncation safe, then extract move-generation helpers and
introduce a search context. Naming and formatting can be handled as focused
refactors with tests kept unchanged.
