#include "eval.h"

void eval_default_config(EvalConfig *config) {
    config->piece_values[PIECE_PAWN] = 100;
    config->piece_values[PIECE_KNIGHT] = 320;
    config->piece_values[PIECE_BISHOP] = 330;
    config->piece_values[PIECE_ROOK] = 500;
    config->piece_values[PIECE_QUEEN] = 900;
    config->piece_values[PIECE_KING] = 0;
    config->doubled_pawn_penalty = 12;
    config->isolated_pawn_penalty = 10;
    config->bishop_pair_bonus = 30;
}

int eval_position(const Board *board, const EvalConfig *config) {
    int score = 0;
    for (int color = CHESS_WHITE; color <= CHESS_BLACK; ++color) {
        int sign = color == CHESS_WHITE ? 1 : -1;
        int bishops = 0;
        for (int piece = PIECE_PAWN; piece <= PIECE_KING; ++piece) {
            uint64_t bits = board->pieces[color][piece];
            while (bits) {
                bits &= bits - 1;
                score += sign * config->piece_values[piece];
                if (piece == PIECE_BISHOP) ++bishops;
            }
        }
        if (bishops >= 2) score += sign * config->bishop_pair_bonus;
        for (int file = 0; file < 8; ++file) {
            int pawns = 0;
            for (int rank = 0; rank < 8; ++rank)
                if (board->squares[rank * 8 + file] == (color == CHESS_WHITE ? PIECE_PAWN : -PIECE_PAWN)) ++pawns;
            if (pawns > 1) score -= sign * config->doubled_pawn_penalty * (pawns - 1);
            if (pawns) {
                bool neighbor = false;
                for (int adjacent = file - 1; adjacent <= file + 1; adjacent += 2) {
                    if (adjacent < 0 || adjacent > 7) continue;
                    for (int rank = 0; rank < 8; ++rank)
                        if (board->squares[rank * 8 + adjacent] == (color == CHESS_WHITE ? PIECE_PAWN : -PIECE_PAWN)) neighbor = true;
                }
                if (!neighbor) score -= sign * config->isolated_pawn_penalty * pawns;
            }
        }
    }
    return board->side_to_move == CHESS_WHITE ? score : -score;
}
