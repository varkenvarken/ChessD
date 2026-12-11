#include "book_epd.h"
#include "config.h"
#include "search.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void test_perft(void) {
    Board board;
    chess_start_position(&board);
    assert(chess_perft(&board, 1) == 20);
    assert(chess_perft(&board, 2) == 400);
    assert(chess_perft(&board, 3) == 8902);
    assert(chess_parse_fen(&board, "r3k2r/p1ppqpb1/bn2pnp1/2pP4/1p2P3/2N2N2/PPQ1BPPP/R1B1K2R w KQkq - 0 1"));
    assert(chess_perft(&board, 1) == 44);
    assert(chess_perft(&board, 2) == 1903);
    assert(chess_parse_fen(&board, "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1"));
    assert(chess_perft(&board, 1) == 14);
    assert(chess_perft(&board, 2) == 191);
    assert(chess_parse_fen(&board, "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1"));
    assert(chess_perft(&board, 1) == 6);
    assert(chess_perft(&board, 2) == 264);
}

static void test_state_restore(void) {
    Board board, original;
    chess_start_position(&board);
    original = board;
    MoveList moves;
    chess_generate_legal(&board, &moves);
    for (size_t i = 0; i < moves.count; ++i) {
        Undo undo;
        chess_make(&board, moves.moves[i], &undo);
        chess_unmake(&board, moves.moves[i], &undo);
        assert(board.hash == original.hash);
        assert(board.history_count == original.history_count);
        assert(board.history_head == original.history_head);
        assert(memcmp(board.history, original.history, sizeof(board.history)) == 0);
        assert(memcmp(board.squares, original.squares, sizeof(board.squares)) == 0);
        assert(memcmp(board.pieces, original.pieces, sizeof(board.pieces)) == 0);
    }
}

static void test_fen_and_eval(void) {
    Board board;
    assert(chess_parse_fen(&board, "4k3/8/8/8/8/8/8/2B1KB2 w - - 0 1"));
    EvalConfig eval;
    eval_default_config(&eval);
    int with_pair = eval_position(&board, &eval);
    eval.bishop_pair_bonus = 0;
    int without_pair = eval_position(&board, &eval);
    assert(with_pair - without_pair == 30);
    assert(!chess_parse_fen(&board, "invalid fen"));
    assert(!chess_parse_fen(&board, "4k3/8/8/8/8/8/8/4K3 w - - 0 1 garbage"));
    assert(!chess_parse_fen(&board, "4k3/8/8/8/8/8/8/4K3 w  - 0 1"));
    assert(!chess_parse_fen(&board, "4k3/8/8/8/8/8/8/4K3 w - d6 0 1"));
}

static void test_configuration(void) {
    EvalConfig eval;
    eval_default_config(&eval);
    FILE *file = fopen("/tmp/chessd-test-config.json", "w");
    assert(file);
    assert(fputs("{\"pawn\": 125, \"bishop_pair_bonus\": 41}", file) >= 0);
    assert(fclose(file) == 0);
    assert(config_load_json("/tmp/chessd-test-config.json", &eval));
    assert(eval.piece_values[PIECE_PAWN] == 125);
    assert(eval.bishop_pair_bonus == 41);
    file = fopen("/tmp/chessd-test-config.json", "w");
    assert(file);
    assert(fputs("{\"pawn\": 01}", file) >= 0);
    assert(fclose(file) == 0);
    assert(!config_load_json("/tmp/chessd-test-config.json", &eval));
    (void)remove("/tmp/chessd-test-config.json");
}

static void test_castling_attacks(void) {
    Board board;
    assert(chess_parse_fen(&board, "4kr2/8/8/8/8/8/8/R3K2R w KQ - 0 1"));
    MoveList moves;
    chess_generate_legal(&board, &moves);
    bool king_side = false, queen_side = false;
    for (size_t i = 0; i < moves.count; ++i) {
        king_side |= (moves.moves[i].flags & MOVE_CASTLE) && moves.moves[i].to == 6;
        queen_side |= (moves.moves[i].flags & MOVE_CASTLE) && moves.moves[i].to == 2;
    }
    assert(!king_side && queen_side);
    assert(chess_parse_fen(&board, "4r1k1/8/8/8/8/8/8/R3K2R w KQ - 0 1"));
    chess_generate_legal(&board, &moves);
    for (size_t i = 0; i < moves.count; ++i) assert(!(moves.moves[i].flags & MOVE_CASTLE));
}

static void test_en_passant(void) {
    Board board, original;
    assert(chess_parse_fen(&board, "4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1"));
    original = board;
    Move move;
    assert(chess_parse_uci_move(&board, "e5d6", &move));
    assert(move.flags & MOVE_EN_PASSANT);
    Undo undo;
    chess_make(&board, move, &undo);
    assert(board.squares[35] == 0);
    chess_unmake(&board, move, &undo);
    assert(board.hash == original.hash);
    assert(memcmp(board.squares, original.squares, sizeof(board.squares)) == 0);
    assert(chess_parse_fen(&board, "k3r3/8/8/3pP3/8/8/8/4K3 w - d6 0 1"));
    assert(!chess_parse_uci_move(&board, "e5d6", &move));
}

static void test_search_and_book(void) {
    Board board;
    chess_start_position(&board);
    EvalConfig eval;
    eval_default_config(&eval);
    atomic_bool stop = false;
    SearchLimits limits = {2, 0, 0, &stop};
    SearchResult result = search_position(&board, &eval, limits);
    assert(result.depth == 2);
    assert(result.pv_length > 0);
    assert(chess_parse_fen(&board, "7k/5Q2/6K1/8/8/8/8/8 w - - 0 1"));
    limits.depth = 1;
    result = search_position(&board, &eval, limits);
    assert(result.score > 29000);
    chess_start_position(&board);
    char fen[128];
    chess_write_fen(&board, fen, sizeof(fen));
    char *counter = strrchr(fen, ' ');
    assert(counter);
    *counter = '\0';
    counter = strrchr(fen, ' ');
    assert(counter);
    *counter = '\0';
    FILE *book = fopen("/tmp/chessd-test-book.epd", "w");
    assert(book);
    assert(fprintf(book, "%s bm e4 d2d4;\n", fen) > 0);
    assert(fclose(book) == 0);
    Move move;
    assert(book_epd_lookup("/tmp/chessd-test-book.epd", &board, &move));
    char uci[6];
    chess_move_to_uci(move, uci);
    assert(strcmp(uci, "e2e4") == 0 || strcmp(uci, "d2d4") == 0);
    assert(!book_epd_lookup("/tmp/chessd-no-such-book.epd", &board, &move));
    book = fopen("/tmp/chessd-test-book.epd", "w");
    assert(book);
    assert(fprintf(book, "%s bm a1a8;\n", fen) > 0);
    assert(fclose(book) == 0);
    assert(!book_epd_lookup("/tmp/chessd-test-book.epd", &board, &move));
    (void)remove("/tmp/chessd-test-book.epd");
}

static void test_draw_rules(void) {
    Board board;
    assert(chess_parse_fen(&board, "4k3/8/8/8/8/8/6Q1/4K3 w - - 0 1"));
    const char *cycle[] = {"g2h2", "e8f8", "h2g2", "f8e8"};
    for (int repeat = 0; repeat < 2; ++repeat) {
        for (size_t i = 0; i < sizeof(cycle) / sizeof(cycle[0]); ++i) {
            Move move;
            assert(chess_parse_uci_move(&board, cycle[i], &move));
            Undo undo;
            chess_make(&board, move, &undo);
        }
    }
    EvalConfig eval;
    eval_default_config(&eval);
    SearchLimits limits = {1, 0, 0, NULL};
    SearchResult result = search_position(&board, &eval, limits);
    assert(result.score == 0);
    assert(chess_parse_fen(&board, "4k3/8/8/8/8/8/6Q1/4K3 w - - 100 51"));
    result = search_position(&board, &eval, limits);
    assert(result.score == 0);
    assert(chess_parse_fen(&board, "4k3/8/8/8/8/8/8/4K3 w - - 0 1"));
    result = search_position(&board, &eval, limits);
    assert(result.score == 0);
    assert(chess_parse_fen(&board, "7k/6Q1/5K2/8/8/8/8/8 b - - 100 1"));
    result = search_position(&board, &eval, limits);
    assert(result.score < -29000);
}

int main(void) {
    test_perft();
    test_state_restore();
    test_fen_and_eval();
    test_configuration();
    test_castling_attacks();
    test_en_passant();
    test_search_and_book();
    test_draw_rules();
    puts("all engine tests passed");
    return 0;
}
