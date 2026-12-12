#ifndef CHESS_H
#define CHESS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { CHESS_WHITE = 0, CHESS_BLACK = 1 };
enum { PIECE_NONE, PIECE_PAWN, PIECE_KNIGHT, PIECE_BISHOP, PIECE_ROOK, PIECE_QUEEN, PIECE_KING };
enum { MOVE_CAPTURE = 1, MOVE_EN_PASSANT = 2, MOVE_CASTLE = 4, MOVE_PAWN_DOUBLE = 8 };
enum { CASTLE_WHITE_KING = 1, CASTLE_WHITE_QUEEN = 2, CASTLE_BLACK_KING = 4, CASTLE_BLACK_QUEEN = 8 };
enum { CHESS_HISTORY_CAPACITY = 512 };

typedef struct {
    uint8_t from, to, promotion, flags;
} Move;

/*
 * squares is the authoritative representation. pieces, occupied, and hash are
 * derived caches and must be recomputed after direct edits to squares,
 * castling, en-passant, or side_to_move with chess_recompute_derived_state().
 * history is a circular list of hashes for repetition checks.
 */
typedef struct {
    uint64_t pieces[2][7];
    uint64_t occupied;
    int8_t squares[64];
    int side_to_move;
    uint8_t castling;
    int8_t ep_square;
    uint16_t halfmove_clock, fullmove_number;
    uint64_t hash;
    uint64_t history[CHESS_HISTORY_CAPACITY];
    uint16_t history_count, history_head;
} Board;

/* State needed to exactly reverse one chess_make call. */
typedef struct {
    int8_t captured_piece;
    int8_t captured_square;
    uint8_t castling;
    int8_t ep_square;
    uint16_t halfmove_clock, fullmove_number;
    uint64_t hash;
    uint64_t overwritten_history;
    uint16_t history_count, history_head;
} Undo;

typedef struct {
    Move moves[256];
    size_t count;
} MoveList;

/* Square indexing is rank * 8 + file: a1 is 0 and h8 is 63. */
void chess_start_position(Board *board);
/* Parses exactly six FEN fields; returns false for malformed positions. */
bool chess_parse_fen(Board *board, const char *fen);
/* Writes a FEN record. Returns false and leaves no valid record when capacity is insufficient. */
bool chess_write_fen(const Board *board, char *out, size_t capacity);
/* Rebuilds pieces, occupancy, and hash from squares and position fields. */
void chess_recompute_derived_state(Board *board);
/* Backward-compatible alias for chess_recompute_derived_state. */
void chess_rebuild(Board *board);

/*
 * Returns the index of the least-significant set bit.
 * Caller must ensure bits is nonzero.
 */
static inline int chess_lsb_index(uint64_t bits) {
#if defined(__GNUC__) || defined(__clang__)
    return __builtin_ctzll(bits);
#else
    int square = 0;
    while (square < 64 && !(bits & (UINT64_C(1) << square))) ++square;
    return square;
#endif
}
/* Uses current board-derived state; invalid arguments return false. */
bool chess_square_attacked(const Board *board, int square, int by_side);
/*
 * Return the attacks from square for piece_type and side. Attacks include the
 * first occupied square on slider rays and do not filter pins or move legality.
 * Requires current board-derived state; invalid arguments return zero.
 */
uint64_t chess_piece_attacks(const Board *board, int square, int piece_type, int side);
/*
 * Return the union of attacks by side. Requires current board-derived state;
 * invalid arguments return zero.
 */
uint64_t chess_attack_map(const Board *board, int side);
bool chess_in_check(const Board *board, int side);
void chess_generate_legal(Board *board, MoveList *moves);
/* Applies a generated legal move and records reversible state in undo. */
void chess_make(Board *board, Move move, Undo *undo);
/* Restores exactly the board state saved by the matching chess_make call. */
void chess_unmake(Board *board, Move move, const Undo *undo);
bool chess_parse_uci_move(Board *board, const char *text, Move *move);
void chess_move_to_uci(Move move, char out[6]);
uint64_t chess_perft(Board *board, unsigned depth);

#endif
