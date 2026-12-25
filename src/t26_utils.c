#include "t26.h"

#include <stddef.h>

const char *t26_version(void) { return T26_VERSION_STRING; }

const char *t26_strerror(t26_error_t error) {
    switch (error) {
    case T26_OK: return "ok";
    case T26_ERR_INVALID_ARGUMENT: return "invalid argument";
    case T26_ERR_INVALID_LETTER: return "invalid letter (expected a-z, whitespace or apostrophe)";
    case T26_ERR_INPUT_TOO_LONG: return "input has more than 64 letters";
    case T26_ERR_NO_MEMORY: return "out of memory";
    case T26_ERR_INTERNAL: return "internal lexicon/index error";
    default: return "unknown error";
    }
}

const char *t26_candidate_kind_name(t26_candidate_kind_t kind) {
    switch (kind) {
    case T26_CAND_EXACT: return "exact";
    case T26_CAND_COMPLETION: return "completion";
    case T26_CAND_FUZZY: return "fuzzy";
    case T26_CAND_PREDICTION: return "prediction";
    default: return "unknown";
    }
}

void t26_query_options_init(t26_query_options_t *options) {
    if (options == NULL) return;
    options->struct_size = (uint32_t)sizeof(*options);
    options->flags = 0u;
    options->max_candidates = 20;
    options->beam_width = 24;
    options->fuzzy_min_exact = 6;
}
