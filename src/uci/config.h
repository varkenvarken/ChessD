#ifndef UCI_CONFIG_H
#define UCI_CONFIG_H

#include "eval.h"
#include <stdbool.h>

/* Reads a flat JSON object of supported evaluation values into config. */
bool config_load_json(const char *path, EvalConfig *config);

#endif
