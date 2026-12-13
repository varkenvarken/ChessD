# Engine call graph

Generated from 32 benchmark positions at search depth 7, using a separate GCC-instrumented build.

Each edge is an exact count of entries into the callee from that instrumented caller, aggregated across call sites. Inlining and sibling-call optimization were disabled so function boundaries are countable. These counts describe the instrumented build and workload, not the optimized engine's runtime or performance.

## Mermaid diagram

```mermaid
flowchart TD
    f0["center_distance"]
    f1["chess_attack_map"]
    f2["chess_generate_legal"]
    f3["chess_in_check"]
    f4["chess_lsb_index"]
    f5["chess_make"]
    f6["chess_move_to_uci"]
    f7["chess_msb_index_nonzero"]
    f8["chess_piece_attacks"]
    f9["chess_square_attacked"]
    f10["chess_unmake"]
    f11["color_of"]
    f12["eval_position"]
    f13["generate_castling_moves"]
    f14["generate_leaper_moves"]
    f15["generate_pawn_moves"]
    f16["generate_pseudo"]
    f17["generate_slider_moves"]
    f18["init_attack_tables"]
    f19["init_piece_square_table"]
    f20["init_zobrist"]
    f21["insufficient_material"]
    f22["is_passed_pawn"]
    f23["is_repetition"]
    f24["king_safety_value"]
    f25["king_square"]
    f26["mobility_count"]
    f27["move_score"]
    f28["negamax"]
    f29["piece_attacks_from"]
    f30["piece_square_value"]
    f31["population_count"]
    f32["push"]
    f33["random_next"]
    f34["run_search"]
    f35["search_position"]
    f36["search_stopped"]
    f37["set_hashed_piece"]
    f38["set_square_piece"]
    f39["slider_attacks_from"]
    f40["type_of"]
    f1 -->|2,276,832,571| f4
    f1 -->|2,276,832,571| f29
    f2 -->|562,637,838| f3
    f2 -->|562,637,838| f5
    f2 -->|562,637,838| f10
    f2 -->|15,859,085| f16
    f3 -->|671,167,999| f4
    f3 -->|671,167,999| f9
    f5 -->|655,306,255| f20
    f5 -->|1,313,953,776| f37
    f5 -->|655,306,255| f40
    f8 -->|1,214,368,227| f29
    f9 -->|1,307,010,706| f39
    f10 -->|1,374,106,139| f38
    f12 -->|153,234,338| f1
    f12 -->|2,276,832,571| f4
    f12 -->|76,617,169| f19
    f12 -->|1,137,895,225| f22
    f12 -->|153,234,338| f24
    f12 -->|985,703,008| f26
    f12 -->|1,225,874,704| f31
    f13 -->|15,859,085| f3
    f13 -->|2,893,014| f9
    f13 -->|1,431,707| f32
    f14 -->|118,312,666| f11
    f14 -->|154,956,038| f32
    f15 -->|47,519,736| f11
    f15 -->|159,874,764| f32
    f16 -->|238,651,821| f4
    f16 -->|15,859,085| f13
    f16 -->|45,558,060| f14
    f16 -->|117,662,880| f15
    f16 -->|75,430,881| f17
    f16 -->|238,651,821| f40
    f17 -->|246,375,329| f4
    f17 -->|75,430,881| f8
    f17 -->|246,375,329| f32
    f18 -->|129,354| f4
    f18 -->|129,354| f7
    f19 -->|1,536| f30
    f20 -->|793| f33
    f24 -->|153,234,338| f8
    f24 -->|153,234,338| f25
    f24 -->|153,234,338| f31
    f25 -->|153,234,338| f4
    f26 -->|985,703,008| f8
    f26 -->|985,703,008| f31
    f28 -->|15,858,310| f2
    f28 -->|92,671,076| f3
    f28 -->|92,667,674| f5
    f28 -->|92,667,674| f10
    f28 -->|76,617,169| f12
    f28 -->|92,667,898| f21
    f28 -->|92,667,898| f23
    f28 -->|3,468,444,258| f27
    f28 -->|92,667,674| f28
    f28 -->|185,335,572| f36
    f29 -->|1,490,056,785| f39
    f30 -->|1,536| f0
    f34 -->|152| f6
    f34 -->|32| f35
    f35 -->|775| f2
    f35 -->|743| f5
    f35 -->|224| f28
    f35 -->|224| f36
    f37 -->|1,374,107,847| f11
    f37 -->|1,313,953,776| f38
    f37 -->|1,374,107,847| f40
    f38 -->|2,748,213,986| f11
    f38 -->|2,748,213,986| f40
    f39 -->|2,797,067,491| f18
```

## Call counts

| Caller | Callee | Invocations |
| --- | --- | ---: |
| `negamax` | `move_score` | 3,468,444,258 |
| `slider_attacks_from` | `init_attack_tables` | 2,797,067,491 |
| `set_square_piece` | `color_of` | 2,748,213,986 |
| `set_square_piece` | `type_of` | 2,748,213,986 |
| `chess_attack_map` | `chess_lsb_index` | 2,276,832,571 |
| `chess_attack_map` | `piece_attacks_from` | 2,276,832,571 |
| `eval_position` | `chess_lsb_index` | 2,276,832,571 |
| `piece_attacks_from` | `slider_attacks_from` | 1,490,056,785 |
| `set_hashed_piece` | `color_of` | 1,374,107,847 |
| `set_hashed_piece` | `type_of` | 1,374,107,847 |
| `chess_unmake` | `set_square_piece` | 1,374,106,139 |
| `chess_make` | `set_hashed_piece` | 1,313,953,776 |
| `set_hashed_piece` | `set_square_piece` | 1,313,953,776 |
| `chess_square_attacked` | `slider_attacks_from` | 1,307,010,706 |
| `eval_position` | `population_count` | 1,225,874,704 |
| `chess_piece_attacks` | `piece_attacks_from` | 1,214,368,227 |
| `eval_position` | `is_passed_pawn` | 1,137,895,225 |
| `eval_position` | `mobility_count` | 985,703,008 |
| `mobility_count` | `chess_piece_attacks` | 985,703,008 |
| `mobility_count` | `population_count` | 985,703,008 |
| `chess_in_check` | `chess_lsb_index` | 671,167,999 |
| `chess_in_check` | `chess_square_attacked` | 671,167,999 |
| `chess_make` | `init_zobrist` | 655,306,255 |
| `chess_make` | `type_of` | 655,306,255 |
| `chess_generate_legal` | `chess_in_check` | 562,637,838 |
| `chess_generate_legal` | `chess_make` | 562,637,838 |
| `chess_generate_legal` | `chess_unmake` | 562,637,838 |
| `generate_slider_moves` | `chess_lsb_index` | 246,375,329 |
| `generate_slider_moves` | `push` | 246,375,329 |
| `generate_pseudo` | `chess_lsb_index` | 238,651,821 |
| `generate_pseudo` | `type_of` | 238,651,821 |
| `negamax` | `search_stopped` | 185,335,572 |
| `generate_pawn_moves` | `push` | 159,874,764 |
| `generate_leaper_moves` | `push` | 154,956,038 |
| `eval_position` | `chess_attack_map` | 153,234,338 |
| `eval_position` | `king_safety_value` | 153,234,338 |
| `king_safety_value` | `chess_piece_attacks` | 153,234,338 |
| `king_safety_value` | `king_square` | 153,234,338 |
| `king_safety_value` | `population_count` | 153,234,338 |
| `king_square` | `chess_lsb_index` | 153,234,338 |
| `generate_leaper_moves` | `color_of` | 118,312,666 |
| `generate_pseudo` | `generate_pawn_moves` | 117,662,880 |
| `negamax` | `chess_in_check` | 92,671,076 |
| `negamax` | `insufficient_material` | 92,667,898 |
| `negamax` | `is_repetition` | 92,667,898 |
| `negamax` | `chess_make` | 92,667,674 |
| `negamax` | `chess_unmake` | 92,667,674 |
| `negamax` | `negamax` | 92,667,674 |
| `eval_position` | `init_piece_square_table` | 76,617,169 |
| `negamax` | `eval_position` | 76,617,169 |
| `generate_pseudo` | `generate_slider_moves` | 75,430,881 |
| `generate_slider_moves` | `chess_piece_attacks` | 75,430,881 |
| `generate_pawn_moves` | `color_of` | 47,519,736 |
| `generate_pseudo` | `generate_leaper_moves` | 45,558,060 |
| `chess_generate_legal` | `generate_pseudo` | 15,859,085 |
| `generate_castling_moves` | `chess_in_check` | 15,859,085 |
| `generate_pseudo` | `generate_castling_moves` | 15,859,085 |
| `negamax` | `chess_generate_legal` | 15,858,310 |
| `generate_castling_moves` | `chess_square_attacked` | 2,893,014 |
| `generate_castling_moves` | `push` | 1,431,707 |
| `init_attack_tables` | `chess_lsb_index` | 129,354 |
| `init_attack_tables` | `chess_msb_index_nonzero` | 129,354 |
| `init_piece_square_table` | `piece_square_value` | 1,536 |
| `piece_square_value` | `center_distance` | 1,536 |
| `init_zobrist` | `random_next` | 793 |
| `search_position` | `chess_generate_legal` | 775 |
| `search_position` | `chess_make` | 743 |
| `search_position` | `negamax` | 224 |
| `search_position` | `search_stopped` | 224 |
| `run_search` | `chess_move_to_uci` | 152 |
| `run_search` | `search_position` | 32 |
