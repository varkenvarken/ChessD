#include "chess.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t zobrist_piece[2][7][64], zobrist_castle[16], zobrist_ep[8], zobrist_side;
static bool zobrist_ready;
static uint64_t pawn_attacks[2][64], knight_attacks[64], king_attacks[64];
enum { RAY_EAST, RAY_NORTH_EAST, RAY_NORTH, RAY_NORTH_WEST,
       RAY_WEST, RAY_SOUTH_WEST, RAY_SOUTH, RAY_SOUTH_EAST, RAY_COUNT };
static const int ray_file_delta[RAY_COUNT] = {1, 1, 0, -1, -1, -1, 0, 1};
static const int ray_rank_delta[RAY_COUNT] = {0, 1, 1, 1, 0, -1, -1, -1};
static const int ray_square_step[RAY_COUNT] = {1, 9, 8, 7, -1, -9, -8, -7};
static uint64_t directional_rays[64][RAY_COUNT];
static uint64_t bishop_masks[64], rook_masks[64];
static uint64_t bishop_attacks[64][512];
static uint64_t rook_attacks[64][4096];
static bool attack_tables_ready;

static int chess_msb_index_nonzero(uint64_t bits);

static void init_attack_tables(void) {
    if (attack_tables_ready) return;
    static const int knight_offsets[8][2] = {
        {1,2},{2,1},{2,-1},{1,-2},{-1,-2},{-2,-1},{-2,1},{-1,2}
    };
    static const int king_offsets[8][2] = {
        {1,0},{1,1},{0,1},{-1,1},{-1,0},{-1,-1},{0,-1},{1,-1}
    };
    for (int square = 0; square < 64; ++square) {
        int file = square & 7, rank = square >> 3;
        for (int i = 0; i < 8; ++i) {
            int knight_file = file + knight_offsets[i][0];
            int knight_rank = rank + knight_offsets[i][1];
            if (knight_file >= 0 && knight_file < 8 &&
                knight_rank >= 0 && knight_rank < 8)
                knight_attacks[square] |= UINT64_C(1) << (knight_rank * 8 + knight_file);

            int king_file = file + king_offsets[i][0];
            int king_rank = rank + king_offsets[i][1];
            if (king_file >= 0 && king_file < 8 &&
                king_rank >= 0 && king_rank < 8)
                king_attacks[square] |= UINT64_C(1) << (king_rank * 8 + king_file);
        }
        for (int file_delta = -1; file_delta <= 1; file_delta += 2) {
            int target_file = file + file_delta;
            if (target_file < 0 || target_file > 7) continue;
            if (rank < 7)
                pawn_attacks[CHESS_WHITE][square] |= UINT64_C(1) << ((rank + 1) * 8 + target_file);
            if (rank > 0)
                pawn_attacks[CHESS_BLACK][square] |= UINT64_C(1) << ((rank - 1) * 8 + target_file);
        }
        for (int direction = 0; direction < RAY_COUNT; ++direction) {
            int target_file = file + ray_file_delta[direction];
            int target_rank = rank + ray_rank_delta[direction];
            while (target_file >= 0 && target_file < 8 &&
                   target_rank >= 0 && target_rank < 8) {
                directional_rays[square][direction] |=
                    UINT64_C(1) << (target_rank * 8 + target_file);
                target_file += ray_file_delta[direction];
                target_rank += ray_rank_delta[direction];
            }
        }
    }
    for (int square = 0; square < 64; ++square) {
        for (int direction = 0; direction < RAY_COUNT; ++direction) {
            bool diagonal = ray_file_delta[direction] != 0 &&
                            ray_rank_delta[direction] != 0;
            uint64_t ray = directional_rays[square][direction];
            if (!ray) continue;
            int blocker = ray_square_step[direction] > 0
                ? chess_lsb_index(ray)
                : chess_msb_index_nonzero(ray);
            while (blocker >= 0) {
                int blocker_file = blocker & 7, blocker_rank = blocker >> 3;
                int next_file = blocker_file + ray_file_delta[direction];
                int next_rank = blocker_rank + ray_rank_delta[direction];
                if (next_file < 0 || next_file >= 8 ||
                    next_rank < 0 || next_rank >= 8)
                    break;
                uint64_t bit = UINT64_C(1) << blocker;
                if (diagonal) bishop_masks[square] |= bit;
                else rook_masks[square] |= bit;
                blocker = next_file + next_rank * 8;
            }
        }
        uint64_t bishop_mask = bishop_masks[square];
        uint64_t rook_mask = rook_masks[square];
        uint64_t bishop_variations = UINT64_C(1) <<
            __builtin_popcountll(bishop_mask);
        uint64_t rook_variations = UINT64_C(1) <<
            __builtin_popcountll(rook_mask);
        for (uint64_t subset = 0; subset < bishop_variations; ++subset) {
            uint64_t occupied = 0, remaining = bishop_mask;
            int bit_index = 0;
            while (remaining) {
                uint64_t bit = remaining & -remaining;
                remaining &= remaining - 1;
                if (subset & (UINT64_C(1) << bit_index)) occupied |= bit;
                ++bit_index;
            }
            uint64_t attacks = 0;
            for (int direction = 0; direction < RAY_COUNT; ++direction) {
                if (ray_file_delta[direction] == 0 ||
                    ray_rank_delta[direction] == 0) continue;
                uint64_t ray = directional_rays[square][direction];
                uint64_t blockers = ray & occupied;
                if (blockers) {
                    int blocker_square = ray_square_step[direction] > 0
                        ? chess_lsb_index(blockers)
                        : chess_msb_index_nonzero(blockers);
                    ray &= ~directional_rays[blocker_square][direction];
                }
                attacks |= ray;
            }
            bishop_attacks[square][subset] = attacks;
        }
        for (uint64_t subset = 0; subset < rook_variations; ++subset) {
            uint64_t occupied = 0, remaining = rook_mask;
            int bit_index = 0;
            while (remaining) {
                uint64_t bit = remaining & -remaining;
                remaining &= remaining - 1;
                if (subset & (UINT64_C(1) << bit_index)) occupied |= bit;
                ++bit_index;
            }
            uint64_t attacks = 0;
            for (int direction = 0; direction < RAY_COUNT; ++direction) {
                if (ray_file_delta[direction] != 0 &&
                    ray_rank_delta[direction] != 0) continue;
                uint64_t ray = directional_rays[square][direction];
                uint64_t blockers = ray & occupied;
                if (blockers) {
                    int blocker_square = ray_square_step[direction] > 0
                        ? chess_lsb_index(blockers)
                        : chess_msb_index_nonzero(blockers);
                    ray &= ~directional_rays[blocker_square][direction];
                }
                attacks |= ray;
            }
            rook_attacks[square][subset] = attacks;
        }
    }
    attack_tables_ready = true;
}

static uint64_t random_next(uint64_t *state) {
    uint64_t x = *state;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    *state = x;
    return x * UINT64_C(2685821657736338717);
}

static void init_zobrist(void) {
    if (zobrist_ready) return;
    uint64_t seed = UINT64_C(0x9e3779b97f4a7c15);
    for (int color = 0; color < 2; ++color)
        for (int piece_type = 1; piece_type <= 6; ++piece_type)
            for (int square = 0; square < 64; ++square)
                zobrist_piece[color][piece_type][square] = random_next(&seed);
    for (int i = 0; i < 16; ++i) zobrist_castle[i] = random_next(&seed);
    for (int i = 0; i < 8; ++i) zobrist_ep[i] = random_next(&seed);
    zobrist_side = random_next(&seed);
    zobrist_ready = true;
}

static int color_of(int8_t piece) { return piece > 0 ? CHESS_WHITE : CHESS_BLACK; }
static int type_of(int8_t piece) { return piece < 0 ? -piece : piece; }

static int chess_msb_index_nonzero(uint64_t bits) {
#if defined(__GNUC__) || defined(__clang__)
    return 63 - __builtin_clzll(bits);
#else
    int square = -1;
    while (bits) {
        bits >>= 1;
        ++square;
    }
    return square;
#endif
}

static void set_square_piece(Board *board, int square, int8_t piece) {
    int8_t previous = board->squares[square];
    if (previous == piece) return;
    uint64_t bit = UINT64_C(1) << square;
    if (previous) {
        board->pieces[color_of(previous)][type_of(previous)] &= ~bit;
        board->occupied &= ~bit;
    }
    if (piece) {
        board->pieces[color_of(piece)][type_of(piece)] |= bit;
        board->occupied |= bit;
    }
    board->squares[square] = piece;
}

static void set_hashed_piece(Board *board, int square, int8_t piece) {
    int8_t previous = board->squares[square];
    if (previous == piece) return;
    if (previous)
        board->hash ^= zobrist_piece[color_of(previous)][type_of(previous)][square];
    if (piece)
        board->hash ^= zobrist_piece[color_of(piece)][type_of(piece)][square];
    set_square_piece(board, square, piece);
}

void chess_recompute_derived_state(Board *board) {
    if (!board) return;
    init_attack_tables();
    memset(board->pieces, 0, sizeof(board->pieces));
    board->occupied = 0;
    for (int square = 0; square < 64; ++square) {
        int8_t piece = board->squares[square];
        if (piece) {
            uint64_t bit = UINT64_C(1) << square;
            board->pieces[color_of(piece)][type_of(piece)] |= bit;
            board->occupied |= bit;
        }
    }
    init_zobrist();
    uint64_t hash = zobrist_castle[board->castling];
    for (int square = 0; square < 64; ++square) {
        int8_t piece = board->squares[square];
        if (piece) hash ^= zobrist_piece[color_of(piece)][type_of(piece)][square];
    }
    if (board->ep_square >= 0) hash ^= zobrist_ep[board->ep_square & 7];
    if (board->side_to_move == CHESS_BLACK) hash ^= zobrist_side;
    board->hash = hash;
}

void chess_rebuild(Board *board) {
    chess_recompute_derived_state(board);
}

void chess_start_position(Board *board) {
    static const char start[] = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";
    (void)chess_parse_fen(board, start);
}

bool chess_parse_fen(Board *board, const char *fen) {
    if (!board || !fen) return false;
    Board parsed;
    memset(&parsed, 0, sizeof(parsed));
    parsed.ep_square = -1;
    parsed.fullmove_number = 1;
    const char *p = fen;
    int rank = 7, file = 0;
    while (*p && *p != ' ') {
        if (*p == '/') {
            if (file != 8 || rank == 0) return false;
            --rank; file = 0; ++p; continue;
        }
        if (isdigit((unsigned char)*p)) {
            int n = *p++ - '0';
            if (n < 1 || n > 8 || file + n > 8) return false;
            file += n; continue;
        }
        int type = 0;
        switch ((unsigned char)tolower((unsigned char)*p)) {
            case 'p': type = PIECE_PAWN; break; case 'n': type = PIECE_KNIGHT; break;
            case 'b': type = PIECE_BISHOP; break; case 'r': type = PIECE_ROOK; break;
            case 'q': type = PIECE_QUEEN; break; case 'k': type = PIECE_KING; break;
            default: return false;
        }
        if (file >= 8) return false;
        parsed.squares[rank * 8 + file++] = isupper((unsigned char)*p) ? (int8_t)type : (int8_t)-type;
        ++p;
    }
    if (rank != 0 || file != 8 || *p++ != ' ') return false;
    if (*p == 'w') parsed.side_to_move = CHESS_WHITE;
    else if (*p == 'b') parsed.side_to_move = CHESS_BLACK;
    else return false;
    ++p;
    if (*p++ != ' ') return false;
    if (*p == ' ' || *p == '\0') return false;
    if (*p == '-') ++p;
    else {
        while (*p && *p != ' ') {
            uint8_t right;
            switch (*p++) {
                case 'K': right = CASTLE_WHITE_KING; break;
                case 'Q': right = CASTLE_WHITE_QUEEN; break;
                case 'k': right = CASTLE_BLACK_KING; break;
                case 'q': right = CASTLE_BLACK_QUEEN; break;
                default: return false;
            }
            if (parsed.castling & right) return false;
            parsed.castling |= right;
        }
    }
    if (*p++ != ' ') return false;
    if (*p == ' ' || *p == '\0') return false;
    if (*p != '-') {
        if (p[0] < 'a' || p[0] > 'h' || p[1] < '1' || p[1] > '8') return false;
        parsed.ep_square = (int8_t)((p[1] - '1') * 8 + p[0] - 'a');
        if ((parsed.side_to_move == CHESS_WHITE && p[1] != '6') ||
            (parsed.side_to_move == CHESS_BLACK && p[1] != '3')) return false;
        int captured_pawn_square = parsed.ep_square + (parsed.side_to_move == CHESS_WHITE ? -8 : 8);
        if (parsed.squares[(int)parsed.ep_square] != 0 ||
            parsed.squares[captured_pawn_square] != (parsed.side_to_move == CHESS_WHITE ? -PIECE_PAWN : PIECE_PAWN)) return false;
        p += 2;
    } else ++p;
    if (*p++ != ' ') return false;
    if (*p < '0' || *p > '9') return false;
    char *end = NULL;
    unsigned long half = strtoul(p, &end, 10);
    if (end == p || half > UINT16_MAX || *end != ' ') return false;
    p = end + 1;
    if (*p < '0' || *p > '9') return false;
    unsigned long full = strtoul(p, &end, 10);
    if (end == p || full == 0 || full > UINT16_MAX) return false;
    while (*end && isspace((unsigned char)*end)) ++end;
    if (*end) return false;
    parsed.halfmove_clock = (uint16_t)half;
    parsed.fullmove_number = (uint16_t)full;
    int kings[2] = {0, 0};
    for (int s = 0; s < 64; ++s) {
        if (parsed.squares[s] == PIECE_KING) ++kings[CHESS_WHITE];
        if (parsed.squares[s] == -PIECE_KING) ++kings[CHESS_BLACK];
    }
    if (kings[0] != 1 || kings[1] != 1) return false;
    chess_recompute_derived_state(&parsed);
    parsed.history[0] = parsed.hash;
    parsed.history_count = 1;
    parsed.history_head = 1;
    *board = parsed;
    return true;
}

bool chess_write_fen(const Board *board, char *out, size_t capacity) {
    if (!board || !out || !capacity) return false;
    if (capacity < 2) return false;
    size_t used = 0;
#define FEN_APPEND_CHAR(character) do { \
        if (used + 1 >= capacity) return false; \
        out[used++] = (character); \
    } while (0)
#define FEN_APPEND_FORMAT(...) do { \
        int written = snprintf(out + used, capacity - used, __VA_ARGS__); \
        if (written < 0 || (size_t)written >= capacity - used) return false; \
        used += (size_t)written; \
    } while (0)
    for (int rank = 7; rank >= 0; --rank) {
        int empty = 0;
        for (int file = 0; file < 8; ++file) {
            int8_t piece = board->squares[rank * 8 + file];
            if (!piece) { ++empty; continue; }
            if (empty) { FEN_APPEND_FORMAT("%d", empty); empty = 0; }
            static const char chars[] = " pnbrqk";
            char c = chars[type_of(piece)];
            if (piece < 0) c = (char)tolower((unsigned char)c);
            FEN_APPEND_CHAR(c);
        }
        if (empty) FEN_APPEND_CHAR((char)('0' + empty));
        if (rank) FEN_APPEND_CHAR('/');
    }
    FEN_APPEND_FORMAT(" %c ", board->side_to_move ? 'b' : 'w');
    if (board->castling == 0) FEN_APPEND_CHAR('-');
    else {
        if (board->castling & CASTLE_WHITE_KING) FEN_APPEND_CHAR('K');
        if (board->castling & CASTLE_WHITE_QUEEN) FEN_APPEND_CHAR('Q');
        if (board->castling & CASTLE_BLACK_KING) FEN_APPEND_CHAR('k');
        if (board->castling & CASTLE_BLACK_QUEEN) FEN_APPEND_CHAR('q');
    }
    FEN_APPEND_CHAR(' ');
    if (board->ep_square < 0) FEN_APPEND_CHAR('-');
    else {
        FEN_APPEND_CHAR((char)('a' + (board->ep_square & 7)));
        FEN_APPEND_CHAR((char)('1' + (board->ep_square >> 3)));
    }
    FEN_APPEND_FORMAT(" %u %u", board->halfmove_clock, board->fullmove_number);
    out[used] = '\0';
#undef FEN_APPEND_FORMAT
#undef FEN_APPEND_CHAR
    return true;
}

static uint64_t slider_attacks_from(uint64_t occupied, int square,
                                    bool diagonal, bool orthogonal) {
    init_attack_tables();
    uint64_t attacks = 0;
    if (diagonal) {
        uint64_t mask = bishop_masks[square];
        uint64_t index;
#if defined(__GNUC__) || defined(__clang__)
        if (__builtin_cpu_supports("bmi2")) {
            __asm__ volatile("pextq %2, %1, %0"
                             : "=r"(index)
                             : "r"(occupied), "r"(mask)
                             :);
        } else {
            index = 0;
            unsigned bit_index = 0;
            while (mask) {
                uint64_t bit = mask & -mask;
                if (occupied & bit) index |= UINT64_C(1) << bit_index;
                mask &= mask - 1;
                ++bit_index;
            }
        }
#else
        index = 0;
        unsigned bit_index = 0;
        while (mask) {
            uint64_t bit = mask & -mask;
            if (occupied & bit) index |= UINT64_C(1) << bit_index;
            mask &= mask - 1;
            ++bit_index;
        }
#endif
        attacks |= bishop_attacks[square][index];
    }
    if (orthogonal) {
        uint64_t mask = rook_masks[square];
        uint64_t index;
#if defined(__GNUC__) || defined(__clang__)
        if (__builtin_cpu_supports("bmi2")) {
            __asm__ volatile("pextq %2, %1, %0"
                             : "=r"(index)
                             : "r"(occupied), "r"(mask)
                             :);
        } else {
            index = 0;
            unsigned bit_index = 0;
            while (mask) {
                uint64_t bit = mask & -mask;
                if (occupied & bit) index |= UINT64_C(1) << bit_index;
                mask &= mask - 1;
                ++bit_index;
            }
        }
#else
        index = 0;
        unsigned bit_index = 0;
        while (mask) {
            uint64_t bit = mask & -mask;
            if (occupied & bit) index |= UINT64_C(1) << bit_index;
            mask &= mask - 1;
            ++bit_index;
        }
#endif
        attacks |= rook_attacks[square][index];
    }
    return attacks;
}

static uint64_t piece_attacks_from(uint64_t occupied, int square,
                                   int piece_type, int side) {
    switch (piece_type) {
        case PIECE_PAWN: return pawn_attacks[side][square];
        case PIECE_KNIGHT: return knight_attacks[square];
        case PIECE_BISHOP: return slider_attacks_from(occupied, square, true, false);
        case PIECE_ROOK: return slider_attacks_from(occupied, square, false, true);
        case PIECE_QUEEN: return slider_attacks_from(occupied, square, true, true);
        case PIECE_KING: return king_attacks[square];
        default: return 0;
    }
}

// TODO: board is never null, so check is superfluous
// TODO: square is guaranteed to be 0 >= square <= 63, so check is superfluous
uint64_t chess_piece_attacks(const Board *board, int square, int piece_type, int side) {
    if (!board || square < 0 || square >= 64 ||
        side < CHESS_WHITE || side > CHESS_BLACK)
        return 0;
    return piece_attacks_from(board->occupied, square, piece_type, side);
}

// TODO: board is never null, so check is superfluous
// TODO: never called with an illegal side, so check is superfluous at this level
uint64_t chess_attack_map(const Board *board, int side) {
    if (!board || side < CHESS_WHITE || side > CHESS_BLACK) return 0;
    uint64_t attacks = 0;
    for (int piece = PIECE_PAWN; piece <= PIECE_KING; ++piece) {
        uint64_t pieces = board->pieces[side][piece];
        while (pieces) {
            int square = chess_lsb_index(pieces);
            pieces &= pieces - 1;
            attacks |= piece_attacks_from(board->occupied, square, piece, side);
        }
    }
    return attacks;
}

// TODO: board is never null, so check is superfluous
// TODO: square is guaranteed to be 0 >= square <= 63, so check is superfluous
// TODO: never called with an illegal side, so check is superfluous at this level
bool chess_square_attacked(const Board *board, int square, int by_side) {
    if (!board || square < 0 || square >= 64 ||
        by_side < CHESS_WHITE || by_side > CHESS_BLACK)
        return false;
    uint64_t pawns = board->pieces[by_side][PIECE_PAWN];
    if (pawn_attacks[1 - by_side][square] & pawns) return true;
    if (knight_attacks[square] & board->pieces[by_side][PIECE_KNIGHT]) return true;
    if (king_attacks[square] & board->pieces[by_side][PIECE_KING]) return true;
    uint64_t orthogonal = board->pieces[by_side][PIECE_ROOK] |
                          board->pieces[by_side][PIECE_QUEEN];
    if (slider_attacks_from(board->occupied, square, false, true) & orthogonal) return true;
    uint64_t diagonal = board->pieces[by_side][PIECE_BISHOP] |
                       board->pieces[by_side][PIECE_QUEEN];
    return (slider_attacks_from(board->occupied, square, true, false) & diagonal) != 0;
}

bool chess_in_check(const Board *board, int side) {
    uint64_t kings = board->pieces[side][PIECE_KING];
    if (!kings) return true;
    int square = chess_lsb_index(kings);
    return chess_square_attacked(board, square, 1 - side);
}

void chess_make(Board *board, Move move, Undo *undo) {
    init_zobrist();
    int from = move.from, to = move.to;
    int8_t piece = board->squares[from];
    undo->captured_piece = board->squares[to];
    undo->captured_square = (int8_t)to;
    if (move.flags & MOVE_EN_PASSANT) {
        undo->captured_square = (int8_t)(to + (board->side_to_move == CHESS_WHITE ? -8 : 8));
        undo->captured_piece = board->squares[(int)undo->captured_square];
    }
    undo->castling = board->castling;
    undo->ep_square = board->ep_square;
    undo->halfmove_clock = board->halfmove_clock;
    undo->fullmove_number = board->fullmove_number;
    undo->hash = board->hash;
    undo->history_count = board->history_count;
    undo->history_head = board->history_head;
    undo->overwritten_history = board->history[board->history_head];
    board->hash ^= zobrist_castle[board->castling];
    if (board->ep_square >= 0) board->hash ^= zobrist_ep[board->ep_square & 7];
    if (move.flags & MOVE_EN_PASSANT)
        set_hashed_piece(board, (int)undo->captured_square, 0);
    set_hashed_piece(board, from, 0);
    set_hashed_piece(board, to,
        move.promotion ? (int8_t)(piece > 0 ? move.promotion : -move.promotion) : piece);
    if (move.flags & MOVE_CASTLE) {
        int rook_from = to > from ? to + 1 : to - 2;
        int rook_to = to > from ? to - 1 : to + 1;
        int8_t rook = board->squares[rook_from];
        set_hashed_piece(board, rook_from, 0);
        set_hashed_piece(board, rook_to, rook);
    }
    board->castling &= (uint8_t)~((from == 4 || to == 4) ? (CASTLE_WHITE_KING | CASTLE_WHITE_QUEEN) : 0);
    board->castling &= (uint8_t)~((from == 60 || to == 60) ? (CASTLE_BLACK_KING | CASTLE_BLACK_QUEEN) : 0);
    if (from == 0 || to == 0) board->castling &= (uint8_t)~CASTLE_WHITE_QUEEN;
    if (from == 7 || to == 7) board->castling &= (uint8_t)~CASTLE_WHITE_KING;
    if (from == 56 || to == 56) board->castling &= (uint8_t)~CASTLE_BLACK_QUEEN;
    if (from == 63 || to == 63) board->castling &= (uint8_t)~CASTLE_BLACK_KING;
    board->ep_square = move.flags & MOVE_PAWN_DOUBLE ? (int8_t)((from + to) / 2) : -1;
    if (type_of(piece) == PIECE_PAWN || undo->captured_piece) board->halfmove_clock = 0;
    else if (board->halfmove_clock < UINT16_MAX) ++board->halfmove_clock;
    if (board->side_to_move == CHESS_BLACK && board->fullmove_number < UINT16_MAX) ++board->fullmove_number;
    board->side_to_move = 1 - board->side_to_move;
    board->hash ^= zobrist_side;
    board->hash ^= zobrist_castle[board->castling];
    if (board->ep_square >= 0) board->hash ^= zobrist_ep[board->ep_square & 7];
    board->history[board->history_head] = board->hash;
    board->history_head = (uint16_t)((board->history_head + 1) % CHESS_HISTORY_CAPACITY);
    if (board->history_count < CHESS_HISTORY_CAPACITY) ++board->history_count;
}

void chess_unmake(Board *board, Move move, const Undo *undo) {
    board->side_to_move = 1 - board->side_to_move;
    int8_t piece = board->squares[move.to];
    set_square_piece(board, move.to, 0);
    set_square_piece(board, move.from,
        move.promotion ? (int8_t)(board->side_to_move == CHESS_WHITE ? PIECE_PAWN : -PIECE_PAWN) : piece);
    if (move.flags & MOVE_CASTLE) {
        int rook_from = move.to > move.from ? move.to + 1 : move.to - 2;
        int rook_to = move.to > move.from ? move.to - 1 : move.to + 1;
        int8_t rook = board->squares[rook_to];
        set_square_piece(board, rook_to, 0);
        set_square_piece(board, rook_from, rook);
    }
    if (undo->captured_piece)
        set_square_piece(board, (int)undo->captured_square, undo->captured_piece);
    board->castling = undo->castling;
    board->ep_square = undo->ep_square;
    board->halfmove_clock = undo->halfmove_clock;
    board->fullmove_number = undo->fullmove_number;
    board->history[undo->history_head] = undo->overwritten_history;
    board->history_count = undo->history_count;
    board->history_head = undo->history_head;
    board->hash = undo->hash;
}

static void push(MoveList *list, int from, int to, int promotion, int flags) {
    if (list->count < sizeof(list->moves) / sizeof(list->moves[0]))
        list->moves[list->count++] = (Move){(uint8_t)from, (uint8_t)to, (uint8_t)promotion, (uint8_t)flags};
}

static void generate_pawn_moves(const Board *board, MoveList *list, int from, int side) {
    int rank = from >> 3;
    int file = from & 7;
    int step = side == CHESS_WHITE ? 8 : -8;
    int start_rank = side == CHESS_WHITE ? 1 : 6;
    int promotion_rank = side == CHESS_WHITE ? 7 : 0;
    int one_step = from + step;

    if (one_step >= 0 && one_step < 64 && !board->squares[one_step]) {
        if ((one_step >> 3) == promotion_rank) {
            for (int promotion = PIECE_QUEEN; promotion >= PIECE_KNIGHT; --promotion)
                push(list, from, one_step, promotion, 0);
        } else {
            push(list, from, one_step, 0, 0);
            int two_steps = from + step * 2;
            if (rank == start_rank && !board->squares[two_steps])
                push(list, from, two_steps, 0, MOVE_PAWN_DOUBLE);
        }
    }

    for (int file_delta = -1; file_delta <= 1; file_delta += 2) {
        int destination_file = file + file_delta;
        int destination = from + step + file_delta;
        if (destination_file < 0 || destination_file > 7 || destination < 0 || destination >= 64) continue;
        int8_t captured = board->squares[destination];
        if (captured && color_of(captured) != side) {
            if ((destination >> 3) == promotion_rank) {
                for (int promotion = PIECE_QUEEN; promotion >= PIECE_KNIGHT; --promotion)
                    push(list, from, destination, promotion, MOVE_CAPTURE);
            } else {
                push(list, from, destination, 0, MOVE_CAPTURE);
            }
        } else if (destination == board->ep_square) {
            push(list, from, destination, 0, MOVE_EN_PASSANT | MOVE_CAPTURE);
        }
    }
}

static void generate_leaper_moves(const Board *board, MoveList *list, int from, int piece_type, int side) {
    static const int knight_offsets[8][2] = {{1,2},{2,1},{2,-1},{1,-2},{-1,-2},{-2,-1},{-2,1},{-1,2}};
    static const int king_offsets[8][2] = {{1,0},{1,1},{0,1},{-1,1},{-1,0},{-1,-1},{0,-1},{1,-1}};
    const int (*offsets)[2] = piece_type == PIECE_KNIGHT ? knight_offsets : king_offsets;
    int file = from & 7;
    int rank = from >> 3;
    for (int i = 0; i < 8; ++i) {
        int destination_file = file + offsets[i][0];
        int destination_rank = rank + offsets[i][1];
        if (destination_file < 0 || destination_file > 7 ||
            destination_rank < 0 || destination_rank > 7) continue;
        int destination = destination_rank * 8 + destination_file;
        int8_t occupant = board->squares[destination];
        if (!occupant || color_of(occupant) != side)
            push(list, from, destination, 0, occupant ? MOVE_CAPTURE : 0);
    }
}

static void generate_slider_moves(const Board *board, MoveList *list, int from, int piece_type, int side) {
    uint64_t friendly = 0;
    for (int type = PIECE_PAWN; type <= PIECE_KING; ++type)
        friendly |= board->pieces[side][type];
    uint64_t destinations = chess_piece_attacks(board, from, piece_type, side) & ~friendly;
    while (destinations) {
        int destination = chess_lsb_index(destinations);
        destinations &= destinations - 1;
        int8_t occupant = board->squares[destination];
        push(list, from, destination, 0, occupant ? MOVE_CAPTURE : 0);
    }
}

static void generate_castling_moves(const Board *board, MoveList *list, int from, int side) {
    if (chess_in_check(board, side)) return;
    if (side == CHESS_WHITE && from == 4) {
        if ((board->castling & CASTLE_WHITE_KING) &&
            board->squares[5] == 0 && board->squares[6] == 0 &&
            board->squares[7] == PIECE_ROOK &&
            !chess_square_attacked(board, 5, CHESS_BLACK) &&
            !chess_square_attacked(board, 6, CHESS_BLACK))
            push(list, 4, 6, 0, MOVE_CASTLE);
        if ((board->castling & CASTLE_WHITE_QUEEN) &&
            board->squares[1] == 0 && board->squares[2] == 0 &&
            board->squares[3] == 0 && board->squares[0] == PIECE_ROOK &&
            !chess_square_attacked(board, 3, CHESS_BLACK) &&
            !chess_square_attacked(board, 2, CHESS_BLACK))
            push(list, 4, 2, 0, MOVE_CASTLE);
    } else if (side == CHESS_BLACK && from == 60) {
        if ((board->castling & CASTLE_BLACK_KING) &&
            board->squares[61] == 0 && board->squares[62] == 0 &&
            board->squares[63] == -PIECE_ROOK &&
            !chess_square_attacked(board, 61, CHESS_WHITE) &&
            !chess_square_attacked(board, 62, CHESS_WHITE))
            push(list, 60, 62, 0, MOVE_CASTLE);
        if ((board->castling & CASTLE_BLACK_QUEEN) &&
            board->squares[57] == 0 && board->squares[58] == 0 &&
            board->squares[59] == 0 && board->squares[56] == -PIECE_ROOK &&
            !chess_square_attacked(board, 59, CHESS_WHITE) &&
            !chess_square_attacked(board, 58, CHESS_WHITE))
            push(list, 60, 58, 0, MOVE_CASTLE);
    }
}

static void generate_pseudo(const Board *board, MoveList *list) {
    list->count = 0;
    int side = board->side_to_move;
    uint64_t pieces = 0;
    for (int piece_type = PIECE_PAWN; piece_type <= PIECE_KING; ++piece_type)
        pieces |= board->pieces[side][piece_type];
    while (pieces) {
        int square = chess_lsb_index(pieces);
        pieces &= pieces - 1;
        int8_t piece = board->squares[square];
        int piece_type = type_of(piece);
        if (piece_type == PIECE_PAWN) generate_pawn_moves(board, list, square, side);
        else if (piece_type == PIECE_KNIGHT || piece_type == PIECE_KING)
            generate_leaper_moves(board, list, square, piece_type, side);
        else if (piece_type == PIECE_BISHOP || piece_type == PIECE_ROOK || piece_type == PIECE_QUEEN)
            generate_slider_moves(board, list, square, piece_type, side);
        if (piece_type == PIECE_KING) generate_castling_moves(board, list, square, side);
    }
}

void chess_generate_legal(Board *board, MoveList *moves) {
    MoveList pseudo;
    generate_pseudo(board, &pseudo);
    moves->count = 0;
    for (size_t i = 0; i < pseudo.count; ++i) {
        Move m = pseudo.moves[i]; Undo undo;
        chess_make(board, m, &undo);
        bool legal = !chess_in_check(board, 1 - board->side_to_move);
        chess_unmake(board, m, &undo);
        if (legal) moves->moves[moves->count++] = m;
    }
}

void chess_move_to_uci(Move move, char out[6]) {
    out[0] = (char)('a' + (move.from & 7)); out[1] = (char)('1' + (move.from >> 3));
    out[2] = (char)('a' + (move.to & 7)); out[3] = (char)('1' + (move.to >> 3));
    out[4] = move.promotion ? " pnbrqk"[move.promotion] : '\0';
    out[5] = '\0';
}

bool chess_parse_uci_move(Board *board, const char *text, Move *move) {
    if (!text || strlen(text) < 4) return false;
    MoveList list; chess_generate_legal(board, &list);
    for (size_t i = 0; i < list.count; ++i) {
        char uci[6]; chess_move_to_uci(list.moves[i], uci);
        if (strcmp(uci, text) == 0) { *move = list.moves[i]; return true; }
    }
    return false;
}

uint64_t chess_perft(Board *board, unsigned depth) {
    if (!depth) return 1;
    MoveList moves; chess_generate_legal(board, &moves);
    uint64_t nodes = 0;
    for (size_t i = 0; i < moves.count; ++i) {
        Undo undo; chess_make(board, moves.moves[i], &undo);
        nodes += chess_perft(board, depth - 1);
        chess_unmake(board, moves.moves[i], &undo);
    }
    return nodes;
}
