#include "search.h"

#include <time.h>
#include <string.h>

enum { MAX_PLY = 96, MATE_SCORE = 30000 };
/*
 * EXACT scores are fully searched; LOWER means the score is at least this
 * value and UPPER means it is no more than this value.
 */
enum TTBound { TT_BOUND_EXACT = 0, TT_BOUND_LOWER = 1, TT_BOUND_UPPER = 2 };
typedef struct {
    uint64_t key;
    Move move;
    int score;
    int depth;
    enum TTBound bound;
} TTEntry;

typedef struct {
    TTEntry table[1u << 18];
    uint64_t nodes;
    uint64_t node_limit;
    uint64_t deadline_ms;
    atomic_bool *stop_flag;
    const EvalConfig *active_eval;
} SearchContext;

static uint64_t now_ms(void) {
    struct timespec ts;
    (void)clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

static bool search_stopped(const SearchContext *context) {
    if (context->stop_flag && atomic_load(context->stop_flag)) return true;
    if (context->node_limit && context->nodes >= context->node_limit) return true;
    if (context->deadline_ms && now_ms() >= context->deadline_ms) return true;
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
            int square = chess_lsb_index(bishops);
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

static int negamax(Board *board, SearchContext *context, int depth, int alpha, int beta, int ply) {
    ++context->nodes;
    if (search_stopped(context)) return 0;
    bool draw = board->halfmove_clock >= 100 || is_repetition(board) || insufficient_material(board);
    bool checked = chess_in_check(board, board->side_to_move);
    if (depth <= 0 || ply >= MAX_PLY) {
        if (!checked) return draw ? 0 : eval_position(board, context->active_eval);
        MoveList evasions;
        chess_generate_legal(board, &evasions);
        if (!evasions.count) return -MATE_SCORE + ply;
        return draw ? 0 : eval_position(board, context->active_eval);
    }
    if (draw && !checked) return 0;
    int original_alpha = alpha;
    TTEntry *entry = &context->table[board->hash & ((1u << 18) - 1)];
    Move ttmove = {0, 0, 0, 0};
    if (entry->key == board->hash) {
        ttmove = entry->move;
        if (entry->depth >= depth) {
            if (entry->bound == TT_BOUND_EXACT) return entry->score;
            if (entry->bound == TT_BOUND_LOWER && entry->score > alpha) alpha = entry->score;
            if (entry->bound == TT_BOUND_UPPER && entry->score < beta) beta = entry->score;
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
        int score = -negamax(board, context, depth - 1, -beta, -alpha, ply + 1);
        chess_unmake(board, moves.moves[i], &undo);
        if (search_stopped(context)) return 0;
        if (score > alpha) { alpha = score; best_move = moves.moves[i]; }
        if (alpha >= beta) break;
    }
    /*
     * The table is direct-mapped. Entries are replaced unconditionally on
     * storage; every read first verifies the full Zobrist key.
     */
    entry->key = board->hash;
    entry->move = best_move;
    entry->depth = depth;
    entry->score = alpha;
    entry->bound = alpha <= original_alpha ? TT_BOUND_UPPER :
                   alpha >= original_beta ? TT_BOUND_LOWER : TT_BOUND_EXACT;
    return alpha;
}

SearchResult search_position(Board *board, const EvalConfig *config, SearchLimits limits) {
    SearchResult result = {{0, 0, 0, 0}, 0, 0, 0, {{0, 0, 0, 0}}, 0};
    SearchContext context;
    memset(&context, 0, sizeof(context));
    context.node_limit = limits.nodes;
    context.stop_flag = limits.stop;
    context.deadline_ms = limits.movetime_ms ? now_ms() + limits.movetime_ms : 0;
    context.active_eval = config;
    if (limits.depth == 0) limits.depth = 64;
    MoveList legal;
    chess_generate_legal(board, &legal);
    if (!legal.count) {
        if (chess_in_check(board, board->side_to_move)) result.score = -MATE_SCORE;
        return result;
    }
    result.best_move = legal.moves[0];
    for (unsigned depth = 1; depth <= limits.depth; ++depth) {
        int score = negamax(board, &context, (int)depth, -MATE_SCORE, MATE_SCORE, 0);
        if (search_stopped(&context)) break;
        result.score = score;
        result.depth = depth;
        TTEntry *entry = &context.table[board->hash & ((1u << 18) - 1)];
        if (entry->key == board->hash) result.best_move = entry->move;
        Board pv_board = *board;
        result.pv_length = 0;
        for (unsigned i = 0; i < depth && i < 64; ++i) {
            entry = &context.table[pv_board.hash & ((1u << 18) - 1)];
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
    result.nodes = context.nodes;
    return result;
}
