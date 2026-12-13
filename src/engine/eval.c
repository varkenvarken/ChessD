#include "eval.h"

#include <stdlib.h>
#include <string.h>

/* Conventional full material phase: N/B=1, R=2, Q=4 for both sides. */
enum { MAX_PHASE = 24 };

static int8_t piece_square_table[2][2][7][64];
static bool piece_square_table_ready;

static void init_piece_square_table(void);

void eval_default_config(EvalConfig *config) {
    init_piece_square_table();
    /* Clear the whole struct so new weights and spare piece slots cannot be indeterminate. */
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

/*
 * Return small, dimensionless square bonuses. Rank is converted to the
 * player's forward direction; the caller applies the configurable scale.
 * The king deliberately prefers shelter in the middlegame and centralization
 * in the endgame.
 */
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

static void init_piece_square_table(void) {
    if (piece_square_table_ready) return;
    for (int color = CHESS_WHITE; color <= CHESS_BLACK; ++color) {
        for (int endgame = 0; endgame <= 1; ++endgame) {
            for (int piece = PIECE_PAWN; piece <= PIECE_KING; ++piece) {
                for (int square = 0; square < 64; ++square) {
                    piece_square_table[color][endgame][piece][square] =
                        (int8_t)piece_square_value(piece, square & 7, square >> 3,
                                                   color, endgame != 0);
                }
            }
        }
    }
    piece_square_table_ready = true;
}

static int population_count(uint64_t bits) {
#if defined(__GNUC__) || defined(__clang__)
    return __builtin_popcountll(bits);
#else
    int count = 0;
    while (bits) {
        bits &= bits - 1;
        ++count;
    }
    return count;
#endif
}

/*
 * Count destinations reachable before considering check legality. Friendly
 * occupied squares stop sliders and are excluded; enemy occupied squares are
 * included as potential captures. This cheap feature is not move generation.
 */
static int mobility_count(const Board *board, int square, int piece, int color,
                          uint64_t friendly) {
    return population_count(chess_piece_attacks(board, square, piece, color) & ~friendly);
}

/* A pawn is passed when no opposing pawn can meet it on its file or neighbors. */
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

/* Return the single king square, or -1 for an invalid/incomplete board. */
static int king_square(const Board *board, int color) {
    uint64_t king = board->pieces[color][PIECE_KING];
    return king ? chess_lsb_index(king) : -1;
}

/*
 * Approximate shelter by counting friendly pawns immediately ahead of the
 * king, then subtract attacked neighboring squares. The taper later reduces
 * this middlegame-specific heuristic as major/minor pieces disappear.
 */
static int king_safety_value(const Board *board, int color, uint64_t enemy_attacks) {
    int square = king_square(board, color);
    if (square < 0) return 0;
    int file = square & 7, rank = square >> 3;
    int forward = color == CHESS_WHITE ? 1 : -1;
    int shield = 0;
    int pawn = color == CHESS_WHITE ? PIECE_PAWN : -PIECE_PAWN;
    for (int df = -1; df <= 1; ++df) {
        int f = file + df, r = rank + forward;
        if (f >= 0 && f < 8 && r >= 0 && r < 8 && board->squares[r * 8 + f] == pawn) ++shield;
    }
    uint64_t neighbors = chess_piece_attacks(board, square, PIECE_KING, color);
    int attacked_neighbors = population_count(neighbors & enemy_attacks);
    return shield * 3 - attacked_neighbors;
}

/*
 * Accumulate signed white-minus-black scores in separate middlegame and
 * endgame lanes. Doubled/isolated penalties, bishop pair, and mobility are
 * phase-independent; passed pawns, material, PST, and king safety can vary by
 * lane. Convert to side-to-move perspective only after the two scores blend.
 */
int eval_position(const Board *board, const EvalConfig *config) {
    init_piece_square_table();
    int middlegame = 0, endgame = 0, phase = 0;
    uint64_t attacks[2] = {0, 0};
    uint64_t friendly[2] = {0, 0};
    for (int color = CHESS_WHITE; color <= CHESS_BLACK; ++color)
        for (int piece = PIECE_PAWN; piece <= PIECE_KING; ++piece)
            friendly[color] |= board->pieces[color][piece];
    if (config->king_safety_weight) {
        attacks[CHESS_WHITE] = chess_attack_map(board, CHESS_WHITE);
        attacks[CHESS_BLACK] = chess_attack_map(board, CHESS_BLACK);
    }
    for (int color = CHESS_WHITE; color <= CHESS_BLACK; ++color) {
        int sign = color == CHESS_WHITE ? 1 : -1;
        int bishops = 0;
        for (int piece = PIECE_PAWN; piece <= PIECE_KING; ++piece) {
            uint64_t bits = board->pieces[color][piece];
            while (bits) {
                int square = chess_lsb_index(bits);
                bits &= bits - 1;
                int rank = square >> 3;
                /* Keep two score lanes so material and king placement can change with phase. */
                middlegame += sign * (config->piece_values[piece] +
                    config->piece_square_weight * piece_square_table[color][0][piece][square]);
                endgame += sign * (config->endgame_piece_values[piece] +
                    config->piece_square_weight * piece_square_table[color][1][piece][square]);
                phase += config->phase_piece_weights[piece];
                if (piece == PIECE_BISHOP) ++bishops;
                if (config->mobility_weight &&
                    (piece == PIECE_KNIGHT || piece == PIECE_BISHOP ||
                     piece == PIECE_ROOK || piece == PIECE_QUEEN)) {
                    int mobility = mobility_count(board, square, piece, color,
                                                  friendly[color]);
                    middlegame += sign * config->mobility_weight * mobility;
                    endgame += sign * config->mobility_weight * mobility;
                }
                if (piece == PIECE_PAWN && config->passed_pawn_bonus != 0 &&
                    is_passed_pawn(board, square, color)) {
                    int relative_rank = color == CHESS_WHITE ? rank : 7 - rank;
                    int advance = relative_rank - 1;
                    int bonus = config->passed_pawn_bonus * advance * advance;
                    /* Passed pawns become more valuable nearer promotion and in the endgame. */
                    middlegame += sign * bonus / 2;
                    endgame += sign * bonus;
                }
            }
        }
        if (bishops >= 2) {
            middlegame += sign * config->bishop_pair_bonus;
            endgame += sign * config->bishop_pair_bonus;
        }
        /* Shield/exposure matters primarily in the middlegame, not bare-king endings. */
        if (config->king_safety_weight)
            middlegame += sign * config->king_safety_weight *
                          king_safety_value(board, color, attacks[1 - color]);
        for (int file = 0; file < 8; ++file) {
            uint64_t file_mask = 0;
            for (int rank = 0; rank < 8; ++rank)
                file_mask |= UINT64_C(1) << (rank * 8 + file);
            int pawns = population_count(board->pieces[color][PIECE_PAWN] & file_mask);
            if (pawns > 1) {
                int penalty = config->doubled_pawn_penalty * (pawns - 1);
                middlegame -= sign * penalty;
                endgame -= sign * penalty;
            }
            if (pawns) {
                bool neighbor = false;
                for (int adjacent = file - 1; adjacent <= file + 1; adjacent += 2) {
                    if (adjacent < 0 || adjacent > 7) continue;
                    uint64_t adjacent_mask = 0;
                    for (int rank = 0; rank < 8; ++rank)
                        adjacent_mask |= UINT64_C(1) << (rank * 8 + adjacent);
                    if (board->pieces[color][PIECE_PAWN] & adjacent_mask)
                        neighbor = true;
                }
                if (!neighbor) {
                    int penalty = config->isolated_pawn_penalty * pawns;
                    middlegame -= sign * penalty;
                    endgame -= sign * penalty;
                }
            }
        }
    }
    /* Phase is clamped because promoted or nonstandard FEN material can exceed the normal maximum. */
    if (phase > MAX_PHASE) phase = MAX_PHASE;
    /* Full phase selects middlegame, zero selects endgame, and intermediate scores blend linearly. */
    int score = (middlegame * phase + endgame * (MAX_PHASE - phase)) / MAX_PHASE;
    return board->side_to_move == CHESS_WHITE ? score : -score;
}
