#include "search.h"

#include <time.h>

enum { MAX_PLY = 96, MATE_SCORE = 30000 };
typedef struct { uint64_t key; Move move; int score; int depth; int bound; } TTEntry;
static TTEntry table[1u << 18];
static uint64_t nodes, node_limit, deadline_ms;
static atomic_bool *stop_flag;
static const EvalConfig *active_eval;

static uint64_t now_ms(void) {
    struct timespec ts;
    (void)clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

static bool search_stopped(void) {
    if (stop_flag && atomic_load(stop_flag)) return true;
    if (node_limit && nodes >= node_limit) return true;
    if (deadline_ms && now_ms() >= deadline_ms) return true;
    return false;
}

static bool is_repetition(const Board *board) {
    uint16_t index = board->history_head;
    unsigned matches = 0;
    unsigned reversible = board->halfmove_clock;
    for (unsigned i = 0; i < board->history_count && i <= reversible; ++i) {
        index = (uint16_t)((index + CHESS_HISTORY_CAPACITY - 1) % CHESS_HISTORY_CAPACITY);
        if (board->history[index] == board->hash && ++matches >= 3) return true;
    }
    return false;
}

static bool insufficient_material(const Board *board) {
    if (board->pieces[0][PIECE_PAWN] || board->pieces[1][PIECE_PAWN] ||
        board->pieces[0][PIECE_ROOK] || board->pieces[1][PIECE_ROOK] ||
        board->pieces[0][PIECE_QUEEN] || board->pieces[1][PIECE_QUEEN]) return false;
    int minors = 0, bishop_color = -1;
    bool bishops_same_color = true;
    for (int color = CHESS_WHITE; color <= CHESS_BLACK; ++color) {
        uint64_t knights = board->pieces[color][PIECE_KNIGHT];
        while (knights) { knights &= knights - 1; ++minors; }
        uint64_t bishops = board->pieces[color][PIECE_BISHOP];
        while (bishops) {
            int square = __builtin_ctzll(bishops);
            bishops &= bishops - 1;
            ++minors;
            int square_color = ((square & 7) + (square >> 3)) & 1;
            if (bishop_color < 0) bishop_color = square_color;
            else if (bishop_color != square_color) bishops_same_color = false;
        }
    }
    return minors <= 1 || (minors > 0 && bishops_same_color &&
        !board->pieces[0][PIECE_KNIGHT] && !board->pieces[1][PIECE_KNIGHT]);
}

static int move_score(const Board *board, Move move, Move ttmove) {
    if (move.from == ttmove.from && move.to == ttmove.to && move.promotion == ttmove.promotion) return 1000000;
    int8_t captured = board->squares[move.to];
    return (captured ? 10000 + (captured < 0 ? -captured : captured) * 10 : 0) + move.promotion * 100;
}

static int negamax(Board *board, int depth, int alpha, int beta, int ply) {
    ++nodes;
    if (search_stopped()) return 0;
    bool draw = board->halfmove_clock >= 100 || is_repetition(board) || insufficient_material(board);
    bool checked = chess_in_check(board, board->side_to_move);
    if (depth <= 0 || ply >= MAX_PLY) {
        if (!checked) return draw ? 0 : eval_position(board, active_eval);
        MoveList evasions;
        chess_generate_legal(board, &evasions);
        if (!evasions.count) return -MATE_SCORE + ply;
        return draw ? 0 : eval_position(board, active_eval);
    }
    if (draw && !checked) return 0;
    int original_alpha = alpha;
    TTEntry *entry = &table[board->hash & ((1u << 18) - 1)];
    Move ttmove = {0, 0, 0, 0};
    if (entry->key == board->hash) {
        ttmove = entry->move;
        if (entry->depth >= depth) {
            if (entry->bound == 0) return entry->score;
            if (entry->bound == 1 && entry->score > alpha) alpha = entry->score;
            if (entry->bound == 2 && entry->score < beta) beta = entry->score;
            if (alpha >= beta) return entry->score;
        }
    }
    MoveList moves;
    chess_generate_legal(board, &moves);
    if (!moves.count) return chess_in_check(board, board->side_to_move) ? -MATE_SCORE + ply : 0;
    if (draw) return 0;
    Move best_move = moves.moves[0];
    int original_beta = beta;
    for (size_t i = 0; i < moves.count; ++i) {
        size_t best = i;
        for (size_t j = i + 1; j < moves.count; ++j)
            if (move_score(board, moves.moves[j], ttmove) > move_score(board, moves.moves[best], ttmove)) best = j;
        Move tmp = moves.moves[i]; moves.moves[i] = moves.moves[best]; moves.moves[best] = tmp;
        Undo undo;
        chess_make(board, moves.moves[i], &undo);
        int score = -negamax(board, depth - 1, -beta, -alpha, ply + 1);
        chess_unmake(board, moves.moves[i], &undo);
        if (search_stopped()) return 0;
        if (score > alpha) { alpha = score; best_move = moves.moves[i]; }
        if (alpha >= beta) break;
    }
    entry->key = board->hash;
    entry->move = best_move;
    entry->depth = depth;
    entry->score = alpha;
    entry->bound = alpha <= original_alpha ? 2 : alpha >= original_beta ? 1 : 0;
    return alpha;
}

SearchResult search_position(Board *board, const EvalConfig *config, SearchLimits limits) {
    SearchResult result = {{0, 0, 0, 0}, 0, 0, 0, {{0, 0, 0, 0}}, 0};
    nodes = 0;
    node_limit = limits.nodes;
    stop_flag = limits.stop;
    deadline_ms = limits.movetime_ms ? now_ms() + limits.movetime_ms : 0;
    active_eval = config;
    if (limits.depth == 0) limits.depth = 64;
    MoveList legal;
    chess_generate_legal(board, &legal);
    if (!legal.count) {
        if (chess_in_check(board, board->side_to_move)) result.score = -MATE_SCORE;
        return result;
    }
    result.best_move = legal.moves[0];
    for (unsigned depth = 1; depth <= limits.depth; ++depth) {
        int score = negamax(board, (int)depth, -MATE_SCORE, MATE_SCORE, 0);
        if (search_stopped()) break;
        result.score = score;
        result.depth = depth;
        TTEntry *entry = &table[board->hash & ((1u << 18) - 1)];
        if (entry->key == board->hash) result.best_move = entry->move;
        Board pv_board = *board;
        result.pv_length = 0;
        for (unsigned i = 0; i < depth && i < 64; ++i) {
            entry = &table[pv_board.hash & ((1u << 18) - 1)];
            if (entry->key != pv_board.hash) break;
            MoveList pv_legal;
            chess_generate_legal(&pv_board, &pv_legal);
            bool legal = false;
            for (size_t j = 0; j < pv_legal.count; ++j) {
                Move candidate = pv_legal.moves[j];
                if (candidate.from == entry->move.from && candidate.to == entry->move.to &&
                    candidate.promotion == entry->move.promotion) {
                    result.pv[result.pv_length++] = candidate;
                    Undo undo;
                    chess_make(&pv_board, candidate, &undo);
                    legal = true;
                    break;
                }
            }
            if (!legal) break;
        }
        if (score > MATE_SCORE - 100 || score < -MATE_SCORE + 100) break;
    }
    result.nodes = nodes;
    return result;
}
