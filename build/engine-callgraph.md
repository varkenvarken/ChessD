# Engine call graph

This graph is derived from `build/perf.data`, captured on 2026-12-13 before the
recent sliding-attack, evaluator, and move-generation optimizations. It includes
engine frames rooted at `run_search`; external library and thread frames are
excluded.

The edge labels and table below count sampled call stacks containing each
caller-callee edge. They are **not exact function invocation counts**: this
profile sampled CPU cycles and did not record every function entry.

## Mermaid graph

```mermaid
flowchart TD
    run_search["run_search<br/>12,877 stack samples"]
    search_position["search_position<br/>12,877 stack samples"]
    negamax["negamax<br/>12,876 stack samples"]
    eval_position["eval_position<br/>7,257 stack samples"]
    chess_generate_legal["chess_generate_legal<br/>3,243 stack samples"]
    slider_attacks_from["slider_attacks_from<br/>3,006 stack samples"]
    chess_attack_map["chess_attack_map<br/>1,806 stack samples"]
    chess_make["chess_make<br/>1,761 stack samples"]
    set_hashed_piece["set_hashed_piece<br/>865 stack samples"]
    chess_square_attacked["chess_square_attacked<br/>861 stack samples"]
    popcount["__popcountdi2<br/>627 stack samples"]
    piece_attacks_from["piece_attacks_from<br/>469 stack samples"]
    set_square_piece["set_square_piece<br/>245 stack samples"]
    chess_unmake["chess_unmake<br/>174 stack samples"]
    chess_piece_attacks["chess_piece_attacks<br/>51 stack samples"]
    search_stopped["search_stopped<br/>37 stack samples"]
    chess_in_check["chess_in_check<br/>1 stack sample"]

    run_search -->|12,877| search_position
    search_position -->|12,876| negamax
    negamax -->|12,876 recursive stacks| negamax
    negamax -->|7,257| eval_position
    negamax -->|3,243| chess_generate_legal
    negamax -->|627| popcount
    negamax -->|417| chess_square_attacked
    negamax -->|313| chess_make
    negamax -->|75| set_square_piece
    negamax -->|74| piece_attacks_from
    negamax -->|70| chess_unmake
    negamax -->|51| chess_piece_attacks
    negamax -->|47| slider_attacks_from
    negamax -->|37| search_stopped
    negamax -->|9| set_hashed_piece
    negamax -->|3| chess_attack_map
    negamax -->|1| chess_in_check

    eval_position -->|1,803| chess_attack_map
    eval_position -->|1,098| slider_attacks_from
    eval_position -->|395| piece_attacks_from
    chess_generate_legal -->|1,448| chess_make
    chess_generate_legal -->|444| chess_square_attacked
    chess_generate_legal -->|170| set_square_piece
    chess_generate_legal -->|104| chess_unmake
    chess_generate_legal -->|80| set_hashed_piece
    chess_generate_legal -->|14| slider_attacks_from
    chess_make -->|776| set_hashed_piece
    chess_attack_map -->|1,197| slider_attacks_from
    chess_square_attacked -->|736 recursive stacks| chess_square_attacked
    chess_square_attacked -->|650| slider_attacks_from
```

## Most frequent sampled edges

| Caller | Callee | Stack samples containing edge |
| --- | --- | ---: |
| `run_search` | `search_position` | 12,877 |
| `search_position` | `negamax` | 12,876 |
| `negamax` | `negamax` (recursive) | 12,876 |
| `negamax` | `eval_position` | 7,257 |
| `negamax` | `chess_generate_legal` | 3,243 |
| `eval_position` | `chess_attack_map` | 1,803 |
| `chess_generate_legal` | `chess_make` | 1,448 |
| `chess_attack_map` | `slider_attacks_from` | 1,197 |
| `eval_position` | `slider_attacks_from` | 1,098 |
| `chess_make` | `set_hashed_piece` | 776 |
