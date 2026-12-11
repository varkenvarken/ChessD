#include "chess.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t zobrist_piece[2][7][64], zobrist_castle[16], zobrist_ep[8], zobrist_side;
static bool zobrist_ready;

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
    for (int c = 0; c < 2; ++c)
        for (int p = 1; p <= 6; ++p)
            for (int s = 0; s < 64; ++s) zobrist_piece[c][p][s] = random_next(&seed);
    for (int i = 0; i < 16; ++i) zobrist_castle[i] = random_next(&seed);
    for (int i = 0; i < 8; ++i) zobrist_ep[i] = random_next(&seed);
    zobrist_side = random_next(&seed);
    zobrist_ready = true;
}

static int color_of(int8_t piece) { return piece > 0 ? CHESS_WHITE : CHESS_BLACK; }
static int type_of(int8_t piece) { return piece < 0 ? -piece : piece; }

void chess_rebuild(Board *board) {
    memset(board->pieces, 0, sizeof(board->pieces));
    for (int s = 0; s < 64; ++s) {
        int8_t piece = board->squares[s];
        if (piece) board->pieces[color_of(piece)][type_of(piece)] |= UINT64_C(1) << s;
    }
    init_zobrist();
    uint64_t hash = zobrist_castle[board->castling];
    for (int s = 0; s < 64; ++s) {
        int8_t piece = board->squares[s];
        if (piece) hash ^= zobrist_piece[color_of(piece)][type_of(piece)][s];
    }
    if (board->ep_square >= 0) hash ^= zobrist_ep[board->ep_square & 7];
    if (board->side_to_move == CHESS_BLACK) hash ^= zobrist_side;
    board->hash = hash;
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
    chess_rebuild(&parsed);
    parsed.history[0] = parsed.hash;
    parsed.history_count = 1;
    parsed.history_head = 1;
    *board = parsed;
    return true;
}

void chess_write_fen(const Board *board, char *out, size_t capacity) {
    size_t used = 0;
    if (!capacity) return;
    for (int rank = 7; rank >= 0; --rank) {
        int empty = 0;
        for (int file = 0; file < 8; ++file) {
            int8_t piece = board->squares[rank * 8 + file];
            if (!piece) { ++empty; continue; }
            if (empty) { int n = snprintf(out + used, capacity - used, "%d", empty); if (n > 0) used += (size_t)n; empty = 0; }
            static const char chars[] = " pnbrqk";
            char c = chars[type_of(piece)];
            if (piece < 0) c = (char)tolower((unsigned char)c);
            if (used + 1 < capacity) out[used++] = c;
        }
        if (empty && used + 1 < capacity) out[used++] = (char)('0' + empty);
        if (rank && used + 1 < capacity) out[used++] = '/';
    }
    int n = snprintf(out + used, capacity - used, " %c ", board->side_to_move ? 'b' : 'w');
    if (n > 0) used += (size_t)n;
    if (board->castling == 0) { if (used + 1 < capacity) out[used++] = '-'; }
    else {
        if (board->castling & CASTLE_WHITE_KING && used + 1 < capacity) out[used++] = 'K';
        if (board->castling & CASTLE_WHITE_QUEEN && used + 1 < capacity) out[used++] = 'Q';
        if (board->castling & CASTLE_BLACK_KING && used + 1 < capacity) out[used++] = 'k';
        if (board->castling & CASTLE_BLACK_QUEEN && used + 1 < capacity) out[used++] = 'q';
    }
    if (used + 1 < capacity) out[used++] = ' ';
    if (board->ep_square < 0) { if (used + 1 < capacity) out[used++] = '-'; }
    else if (used + 2 < capacity) { out[used++] = (char)('a' + (board->ep_square & 7)); out[used++] = (char)('1' + (board->ep_square >> 3)); }
    (void)snprintf(out + used, capacity - used, " %u %u", board->halfmove_clock, board->fullmove_number);
}

bool chess_square_attacked(const Board *board, int square, int by_side) {
    int f = square & 7, r = square >> 3;
    int pawn_r = r + (by_side == CHESS_WHITE ? -1 : 1);
    for (int df = -1; df <= 1; df += 2) {
        int pf = f + df;
        if (pf >= 0 && pf < 8 && pawn_r >= 0 && pawn_r < 8 &&
            board->squares[pawn_r * 8 + pf] == (by_side == CHESS_WHITE ? PIECE_PAWN : -PIECE_PAWN)) return true;
    }
    static const int knight[8][2] = {{1,2},{2,1},{2,-1},{1,-2},{-1,-2},{-2,-1},{-2,1},{-1,2}};
    for (int i = 0; i < 8; ++i) {
        int nf = f + knight[i][0], nr = r + knight[i][1];
        if (nf >= 0 && nf < 8 && nr >= 0 && nr < 8 &&
            board->squares[nr * 8 + nf] == (by_side == CHESS_WHITE ? PIECE_KNIGHT : -PIECE_KNIGHT)) return true;
    }
    for (int df = -1; df <= 1; ++df) for (int dr = -1; dr <= 1; ++dr) {
        if (!df && !dr) continue;
        int nf = f + df, nr = r + dr, distance = 1;
        while (nf >= 0 && nf < 8 && nr >= 0 && nr < 8) {
            int8_t pc = board->squares[nr * 8 + nf];
            if (pc) {
                if (color_of(pc) == by_side) {
                    int type = type_of(pc);
                    if (distance == 1 && type == PIECE_KING) return true;
                    if (type == PIECE_QUEEN || ((df == 0 || dr == 0) && type == PIECE_ROOK) ||
                        ((df != 0 && dr != 0) && type == PIECE_BISHOP)) return true;
                }
                break;
            }
            nf += df; nr += dr; ++distance;
        }
    }
    return false;
}

bool chess_in_check(const Board *board, int side) {
    uint64_t kings = board->pieces[side][PIECE_KING];
    if (!kings) return true;
    int square = 0;
    while (!(kings & (UINT64_C(1) << square))) ++square;
    return chess_square_attacked(board, square, 1 - side);
}

void chess_make(Board *board, Move move, Undo *undo) {
    int from = move.from, to = move.to;
    int8_t piece = board->squares[from];
    undo->captured_piece = board->squares[to];
    undo->captured_square = (int8_t)to;
    if (move.flags & MOVE_EN_PASSANT) {
        undo->captured_square = (int8_t)(to + (board->side_to_move == CHESS_WHITE ? -8 : 8));
        undo->captured_piece = board->squares[(int)undo->captured_square];
        board->squares[(int)undo->captured_square] = 0;
    }
    undo->castling = board->castling;
    undo->ep_square = board->ep_square;
    undo->halfmove_clock = board->halfmove_clock;
    undo->fullmove_number = board->fullmove_number;
    undo->hash = board->hash;
    undo->history_count = board->history_count;
    undo->history_head = board->history_head;
    undo->overwritten_history = board->history[board->history_head];
    board->squares[from] = 0;
    board->squares[to] = move.promotion ? (int8_t)(piece > 0 ? move.promotion : -move.promotion) : piece;
    if (move.flags & MOVE_CASTLE) {
        int rook_from = to > from ? to + 1 : to - 2;
        int rook_to = to > from ? to - 1 : to + 1;
        board->squares[rook_to] = board->squares[rook_from];
        board->squares[rook_from] = 0;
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
    chess_rebuild(board);
    board->history[board->history_head] = board->hash;
    board->history_head = (uint16_t)((board->history_head + 1) % CHESS_HISTORY_CAPACITY);
    if (board->history_count < CHESS_HISTORY_CAPACITY) ++board->history_count;
}

void chess_unmake(Board *board, Move move, const Undo *undo) {
    board->side_to_move = 1 - board->side_to_move;
    int8_t piece = board->squares[move.to];
    board->squares[move.from] = move.promotion ? (int8_t)(board->side_to_move == CHESS_WHITE ? PIECE_PAWN : -PIECE_PAWN) : piece;
    board->squares[move.to] = 0;
    if (move.flags & MOVE_CASTLE) {
        int rook_from = move.to > move.from ? move.to + 1 : move.to - 2;
        int rook_to = move.to > move.from ? move.to - 1 : move.to + 1;
        board->squares[rook_from] = board->squares[rook_to];
        board->squares[rook_to] = 0;
    }
    if (undo->captured_piece) board->squares[(int)undo->captured_square] = undo->captured_piece;
    board->castling = undo->castling;
    board->ep_square = undo->ep_square;
    board->halfmove_clock = undo->halfmove_clock;
    board->fullmove_number = undo->fullmove_number;
    board->hash = undo->hash;
    board->history[undo->history_head] = undo->overwritten_history;
    board->history_count = undo->history_count;
    board->history_head = undo->history_head;
    chess_rebuild(board);
}

static void push(MoveList *list, int from, int to, int promotion, int flags) {
    if (list->count < sizeof(list->moves) / sizeof(list->moves[0]))
        list->moves[list->count++] = (Move){(uint8_t)from, (uint8_t)to, (uint8_t)promotion, (uint8_t)flags};
}

static void generate_pseudo(const Board *board, MoveList *list) {
    list->count = 0;
    int side = board->side_to_move;
    for (int from = 0; from < 64; ++from) {
        int8_t piece = board->squares[from];
        if (!piece || color_of(piece) != side) continue;
        int type = type_of(piece), f = from & 7, r = from >> 3;
        if (type == PIECE_PAWN) {
            int step = side == CHESS_WHITE ? 8 : -8, start = side == CHESS_WHITE ? 1 : 6, last = side == CHESS_WHITE ? 7 : 0;
            int one = from + step;
            if (one >= 0 && one < 64 && !board->squares[one]) {
                if ((one >> 3) == last) for (int pr = PIECE_QUEEN; pr >= PIECE_KNIGHT; --pr) push(list, from, one, pr, 0);
                else {
                    push(list, from, one, 0, 0);
                    int two = from + step * 2;
                    if (r == start && !board->squares[two]) push(list, from, two, 0, MOVE_PAWN_DOUBLE);
                }
            }
            for (int df = -1; df <= 1; df += 2) {
                int nf = f + df, to = from + step + df;
                if (nf < 0 || nf > 7 || to < 0 || to >= 64) continue;
                if (board->squares[to] && color_of(board->squares[to]) != side) {
                    if ((to >> 3) == last) for (int pr = PIECE_QUEEN; pr >= PIECE_KNIGHT; --pr) push(list, from, to, pr, MOVE_CAPTURE);
                    else push(list, from, to, 0, MOVE_CAPTURE);
                } else if (to == board->ep_square) push(list, from, to, 0, MOVE_EN_PASSANT | MOVE_CAPTURE);
            }
        } else {
            static const int knight[8][2] = {{1,2},{2,1},{2,-1},{1,-2},{-1,-2},{-2,-1},{-2,1},{-1,2}};
            if (type == PIECE_KNIGHT || type == PIECE_KING) {
                static const int king[8][2] = {{1,0},{1,1},{0,1},{-1,1},{-1,0},{-1,-1},{0,-1},{1,-1}};
                int count = type == PIECE_KNIGHT ? 8 : 8;
                for (int i = 0; i < count; ++i) {
                    int df = type == PIECE_KNIGHT ? knight[i][0] : king[i][0];
                    int dr = type == PIECE_KNIGHT ? knight[i][1] : king[i][1];
                    int nf = f + df, nr = r + dr;
                    if (nf < 0 || nf > 7 || nr < 0 || nr > 7) continue;
                    int to = nr * 8 + nf;
                    if (!board->squares[to] || color_of(board->squares[to]) != side)
                        push(list, from, to, 0, board->squares[to] ? MOVE_CAPTURE : 0);
                }
            }
            if (type == PIECE_BISHOP || type == PIECE_ROOK || type == PIECE_QUEEN) {
                for (int df = -1; df <= 1; ++df) for (int dr = -1; dr <= 1; ++dr) {
                    if (!df && !dr) continue;
                    bool diagonal = df && dr;
                    if (type == PIECE_BISHOP && !diagonal) continue;
                    if (type == PIECE_ROOK && diagonal) continue;
                    int nf = f + df, nr = r + dr;
                    while (nf >= 0 && nf < 8 && nr >= 0 && nr < 8) {
                        int to = nr * 8 + nf;
                        if (!board->squares[to]) push(list, from, to, 0, 0);
                        else { if (color_of(board->squares[to]) != side) push(list, from, to, 0, MOVE_CAPTURE); break; }
                        if (type == PIECE_KING) break;
                        nf += df; nr += dr;
                    }
                }
            }
            if (type == PIECE_KING && !chess_in_check(board, side)) {
                if (side == CHESS_WHITE && from == 4) {
                    if ((board->castling & CASTLE_WHITE_KING) && board->squares[5] == 0 && board->squares[6] == 0 &&
                        board->squares[7] == PIECE_ROOK && !chess_square_attacked(board, 5, CHESS_BLACK) && !chess_square_attacked(board, 6, CHESS_BLACK))
                        push(list, 4, 6, 0, MOVE_CASTLE);
                    if ((board->castling & CASTLE_WHITE_QUEEN) && board->squares[1] == 0 && board->squares[2] == 0 && board->squares[3] == 0 &&
                        board->squares[0] == PIECE_ROOK && !chess_square_attacked(board, 3, CHESS_BLACK) && !chess_square_attacked(board, 2, CHESS_BLACK))
                        push(list, 4, 2, 0, MOVE_CASTLE);
                } else if (side == CHESS_BLACK && from == 60) {
                    if ((board->castling & CASTLE_BLACK_KING) && board->squares[61] == 0 && board->squares[62] == 0 &&
                        board->squares[63] == -PIECE_ROOK && !chess_square_attacked(board, 61, CHESS_WHITE) && !chess_square_attacked(board, 62, CHESS_WHITE))
                        push(list, 60, 62, 0, MOVE_CASTLE);
                    if ((board->castling & CASTLE_BLACK_QUEEN) && board->squares[57] == 0 && board->squares[58] == 0 && board->squares[59] == 0 &&
                        board->squares[56] == -PIECE_ROOK && !chess_square_attacked(board, 59, CHESS_WHITE) && !chess_square_attacked(board, 58, CHESS_WHITE))
                        push(list, 60, 58, 0, MOVE_CASTLE);
                }
            }
        }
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
