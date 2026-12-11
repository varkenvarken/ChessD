#include "eval.h"

#include <stdlib.h>
#include <string.h>

enum { MAX_PHASE = 24 };

void eval_default_config(EvalConfig *config) {
    memset(config, 0, sizeof(*config));
    config->piece_values[PIECE_PAWN] = 100;
    config->piece_values[PIECE_KNIGHT] = 320;
    config->piece_values[PIECE_BISHOP] = 330;
    config->piece_values[PIECE_ROOK] = 500;
    config->piece_values[PIECE_QUEEN] = 900;
    config->piece_values[PIECE_KING] = 0;
    config->endgame_piece_values[PIECE_PAWN] = 120;
    config->endgame_piece_values[PIECE_KNIGHT] = 300;
    config->endgame_piece_values[PIECE_BISHOP] = 320;
    config->endgame_piece_values[PIECE_ROOK] = 510;
    config->endgame_piece_values[PIECE_QUEEN] = 900;
    config->endgame_piece_values[PIECE_KING] = 0;
    config->phase_piece_weights[PIECE_KNIGHT] = 1;
    config->phase_piece_weights[PIECE_BISHOP] = 1;
    config->phase_piece_weights[PIECE_ROOK] = 2;
    config->phase_piece_weights[PIECE_QUEEN] = 4;
    config->doubled_pawn_penalty = 12;
    config->isolated_pawn_penalty = 10;
    config->bishop_pair_bonus = 30;
    config->passed_pawn_bonus = 2;
    config->mobility_weight = 2;
    config->piece_square_weight = 4;
    config->king_safety_weight = 8;
}

static int center_distance(int file, int rank) {
    return abs(2 * file - 7) + abs(2 * rank - 7);
}

static int piece_square_value(int piece, int file, int rank, int color, bool endgame) {
    int relative_rank = color == CHESS_WHITE ? rank : 7 - rank;
    int center = 14 - center_distance(file, rank);
    switch (piece) {
        case PIECE_PAWN:
            return relative_rank * (endgame ? 3 : 2) + center / 3;
        case PIECE_KNIGHT:
            return center * 3;
        case PIECE_BISHOP:
            return center * 2;
        case PIECE_ROOK:
            return relative_rank * 2 + (relative_rank == 6 ? 3 : 0);
        case PIECE_QUEEN:
            return center;
        case PIECE_KING:
            return endgame ? center * 3 : -center * 2;
        default:
            return 0;
    }
}

static int mobility_count(const Board *board, int square, int piece, int color) {
    static const int knight_steps[8][2] = {{1,2},{2,1},{2,-1},{1,-2},{-1,-2},{-2,-1},{-2,1},{-1,2}};
    int file = square & 7, rank = square >> 3, count = 0;
    if (piece == PIECE_KNIGHT) {
        for (size_t i = 0; i < sizeof(knight_steps) / sizeof(knight_steps[0]); ++i) {
            int f = file + knight_steps[i][0], r = rank + knight_steps[i][1];
            if (f >= 0 && f < 8 && r >= 0 && r < 8 &&
                (!board->squares[r * 8 + f] || (board->squares[r * 8 + f] > 0) != (color == CHESS_WHITE))) ++count;
        }
        return count;
    }
    for (int df = -1; df <= 1; ++df) for (int dr = -1; dr <= 1; ++dr) {
        if (!df && !dr) continue;
        bool diagonal = df != 0 && dr != 0;
        if (piece == PIECE_BISHOP && !diagonal) continue;
        if (piece == PIECE_ROOK && diagonal) continue;
        int f = file + df, r = rank + dr;
        while (f >= 0 && f < 8 && r >= 0 && r < 8) {
            int8_t target = board->squares[r * 8 + f];
            if (!target || (target > 0) != (color == CHESS_WHITE)) ++count;
            if (target) break;
            f += df;
            r += dr;
        }
    }
    return count;
}

static bool is_passed_pawn(const Board *board, int square, int color) {
    int file = square & 7, rank = square >> 3;
    int enemy_pawn = color == CHESS_WHITE ? -PIECE_PAWN : PIECE_PAWN;
    for (int f = file - 1; f <= file + 1; ++f) {
        if (f < 0 || f > 7) continue;
        int first = color == CHESS_WHITE ? rank + 1 : 0;
        int limit = color == CHESS_WHITE ? 8 : rank;
        for (int r = first; r < limit; ++r)
            if (board->squares[r * 8 + f] == enemy_pawn) return false;
    }
    return true;
}

static int king_square(const Board *board, int color) {
    uint64_t king = board->pieces[color][PIECE_KING];
    return king ? __builtin_ctzll(king) : -1;
}

static int king_safety_value(const Board *board, int color) {
    int square = king_square(board, color);
    if (square < 0) return 0;
    int file = square & 7, rank = square >> 3;
    int forward = color == CHESS_WHITE ? 1 : -1;
    int shield = 0, attacked_neighbors = 0;
    int pawn = color == CHESS_WHITE ? PIECE_PAWN : -PIECE_PAWN;
    for (int df = -1; df <= 1; ++df) {
        int f = file + df, r = rank + forward;
        if (f >= 0 && f < 8 && r >= 0 && r < 8 && board->squares[r * 8 + f] == pawn) ++shield;
    }
    for (int df = -1; df <= 1; ++df) for (int dr = -1; dr <= 1; ++dr) {
        if (!df && !dr) continue;
        int f = file + df, r = rank + dr;
        if (f >= 0 && f < 8 && r >= 0 && r < 8 &&
            chess_square_attacked(board, r * 8 + f, 1 - color)) ++attacked_neighbors;
    }
    return shield * 3 - attacked_neighbors;
}

int eval_position(const Board *board, const EvalConfig *config) {
    int middlegame = 0, endgame = 0, phase = 0;
    for (int color = CHESS_WHITE; color <= CHESS_BLACK; ++color) {
        int sign = color == CHESS_WHITE ? 1 : -1;
        int bishops = 0;
        for (int piece = PIECE_PAWN; piece <= PIECE_KING; ++piece) {
            uint64_t bits = board->pieces[color][piece];
            while (bits) {
                int square = __builtin_ctzll(bits);
                bits &= bits - 1;
                int file = square & 7, rank = square >> 3;
                middlegame += sign * (config->piece_values[piece] +
                    config->piece_square_weight * piece_square_value(piece, file, rank, color, false));
                endgame += sign * (config->endgame_piece_values[piece] +
                    config->piece_square_weight * piece_square_value(piece, file, rank, color, true));
                phase += config->phase_piece_weights[piece];
                if (piece == PIECE_BISHOP) ++bishops;
                if (piece == PIECE_KNIGHT || piece == PIECE_BISHOP ||
                    piece == PIECE_ROOK || piece == PIECE_QUEEN) {
                    int mobility = mobility_count(board, square, piece, color);
                    middlegame += sign * config->mobility_weight * mobility;
                    endgame += sign * config->mobility_weight * mobility;
                }
                if (piece == PIECE_PAWN && is_passed_pawn(board, square, color)) {
                    int relative_rank = color == CHESS_WHITE ? rank : 7 - rank;
                    int advance = relative_rank - 1;
                    int bonus = config->passed_pawn_bonus * advance * advance;
                    middlegame += sign * bonus / 2;
                    endgame += sign * bonus;
                }
            }
        }
        if (bishops >= 2) {
            middlegame += sign * config->bishop_pair_bonus;
            endgame += sign * config->bishop_pair_bonus;
        }
        middlegame += sign * config->king_safety_weight * king_safety_value(board, color);
        for (int file = 0; file < 8; ++file) {
            int pawns = 0;
            for (int rank = 0; rank < 8; ++rank)
                if (board->squares[rank * 8 + file] == (color == CHESS_WHITE ? PIECE_PAWN : -PIECE_PAWN)) ++pawns;
            if (pawns > 1) {
                int penalty = config->doubled_pawn_penalty * (pawns - 1);
                middlegame -= sign * penalty;
                endgame -= sign * penalty;
            }
            if (pawns) {
                bool neighbor = false;
                for (int adjacent = file - 1; adjacent <= file + 1; adjacent += 2) {
                    if (adjacent < 0 || adjacent > 7) continue;
                    for (int rank = 0; rank < 8; ++rank)
                        if (board->squares[rank * 8 + adjacent] == (color == CHESS_WHITE ? PIECE_PAWN : -PIECE_PAWN)) neighbor = true;
                }
                if (!neighbor) {
                    int penalty = config->isolated_pawn_penalty * pawns;
                    middlegame -= sign * penalty;
                    endgame -= sign * penalty;
                }
            }
        }
    }
    if (phase > MAX_PHASE) phase = MAX_PHASE;
    int score = (middlegame * phase + endgame * (MAX_PHASE - phase)) / MAX_PHASE;
    return board->side_to_move == CHESS_WHITE ? score : -score;
}
