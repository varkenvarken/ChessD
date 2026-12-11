#ifndef EVAL_H
#define EVAL_H

#include "chess.h"

typedef struct {
    int piece_values[7];          /* Middlegame material values, in centipawns. */
    int endgame_piece_values[7];  /* Material values after the phase taper. */
    int phase_piece_weights[7];   /* Non-pawn phase contribution; totals cap at 24. */
    int doubled_pawn_penalty;     /* Penalty per extra same-file pawn. */
    int isolated_pawn_penalty;    /* Penalty per pawn on a file without neighbors. */
    int bishop_pair_bonus;        /* Bonus when both bishops remain. */
    int passed_pawn_bonus;        /* Passed-pawn weight, scaled by advancement squared. */
    int mobility_weight;          /* Centipawns per pseudo-legal reach square. */
    int piece_square_weight;      /* Multiplier for built-in positional tables. */
    int king_safety_weight;       /* Multiplier for pawn shield and nearby attack counts. */
} EvalConfig;

/* Initializes every field, including unused array entries, to deterministic defaults. */
void eval_default_config(EvalConfig *config);
/* Evaluates board without mutation and returns centipawns from side-to-move's view. */
int eval_position(const Board *board, const EvalConfig *config);

#endif
