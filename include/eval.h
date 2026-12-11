#ifndef EVAL_H
#define EVAL_H

#include "chess.h"

typedef struct {
    int piece_values[7];
    int doubled_pawn_penalty;
    int isolated_pawn_penalty;
    int bishop_pair_bonus;
} EvalConfig;

/* Initializes sensible centipawn values and pawn-structure weights. */
void eval_default_config(EvalConfig *config);
/* Returns a centipawn score from the side-to-move perspective. */
int eval_position(const Board *board, const EvalConfig *config);

#endif
