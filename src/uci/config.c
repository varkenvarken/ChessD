#include "config.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool config_load_json(const char *path, EvalConfig *config) {
    FILE *file = fopen(path, "r");
    if (!file) return false;
    char data[8192];
    size_t n = fread(data, 1, sizeof(data) - 1, file);
    bool ok = !ferror(file) && (n < sizeof(data) - 1 || fgetc(file) == EOF);
    (void)fclose(file);
    if (!ok || memchr(data, '\0', n)) return false;
    data[n] = '\0';
    /* Keep this order aligned with keys: supported flat JSON values map directly into EvalConfig. */
    int *values[] = {
        &config->piece_values[PIECE_PAWN], &config->piece_values[PIECE_KNIGHT], &config->piece_values[PIECE_BISHOP],
        &config->piece_values[PIECE_ROOK], &config->piece_values[PIECE_QUEEN],
        &config->endgame_piece_values[PIECE_PAWN], &config->endgame_piece_values[PIECE_KNIGHT],
        &config->endgame_piece_values[PIECE_BISHOP], &config->endgame_piece_values[PIECE_ROOK],
        &config->endgame_piece_values[PIECE_QUEEN],
        &config->phase_piece_weights[PIECE_KNIGHT], &config->phase_piece_weights[PIECE_BISHOP],
        &config->phase_piece_weights[PIECE_ROOK], &config->phase_piece_weights[PIECE_QUEEN],
        &config->doubled_pawn_penalty, &config->isolated_pawn_penalty, &config->bishop_pair_bonus,
        &config->passed_pawn_bonus, &config->mobility_weight, &config->piece_square_weight, &config->king_safety_weight
    };
    static const char *keys[] = {
        "pawn", "knight", "bishop", "rook", "queen",
        "endgame_pawn", "endgame_knight", "endgame_bishop", "endgame_rook", "endgame_queen",
        "phase_knight", "phase_bishop", "phase_rook", "phase_queen",
        "doubled_pawn_penalty", "isolated_pawn_penalty", "bishop_pair_bonus",
        "passed_pawn_bonus", "mobility_weight", "piece_square_weight", "king_safety_weight"
    };
    bool seen[sizeof(keys) / sizeof(keys[0])] = {false};
    char *cursor = data;
#define SKIP_SPACE() do { while (*cursor == ' ' || *cursor == '\t' || *cursor == '\r' || *cursor == '\n') ++cursor; } while (0)
    SKIP_SPACE();
    if (*cursor++ != '{') return false;
    SKIP_SPACE();
    if (*cursor != '}') for (;;) {
        char key[64];
        size_t length = 0;
        if (*cursor++ != '"') return false;
        while (*cursor && *cursor != '"') {
            if (*cursor == '\\' || length + 1 >= sizeof(key)) return false;
            key[length++] = *cursor++;
        }
        if (*cursor++ != '"') return false;
        key[length] = '\0';
        SKIP_SPACE();
        if (*cursor++ != ':') return false;
        SKIP_SPACE();
        if (*cursor < '0' || *cursor > '9' || (*cursor == '0' && cursor[1] >= '0' && cursor[1] <= '9')) return false;
        char *end;
        long value = strtol(cursor, &end, 10);
        if (end == cursor || value > 10000) return false;
        cursor = end;
        size_t i;
        for (i = 0; i < sizeof(keys) / sizeof(keys[0]); ++i) if (strcmp(key, keys[i]) == 0) break;
        if (i == sizeof(keys) / sizeof(keys[0]) || seen[i]) return false;
        seen[i] = true;
        *values[i] = (int)value;
        SKIP_SPACE();
        if (*cursor == '}') break;
        if (*cursor++ != ',') return false;
        SKIP_SPACE();
    }
    ++cursor;
    SKIP_SPACE();
#undef SKIP_SPACE
    return *cursor == '\0';
}
