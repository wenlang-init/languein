#include "pinyin9.h"

#include <stddef.h>
#include <string.h>

const char *pinyin9_version(void) { return PINYIN9_VERSION_STRING; }

const char *pinyin9_strerror(pinyin9_error_t error) {
    switch (error) {
    case PY9_OK: return "ok";
    case PY9_ERR_INVALID_ARGUMENT: return "invalid argument";
    case PY9_ERR_INVALID_DIGIT: return "invalid digit (expected 2-9, whitespace or apostrophe)";
    case PY9_ERR_INPUT_TOO_LONG: return "input has more than 64 digits";
    case PY9_ERR_NO_MEMORY: return "out of memory";
    case PY9_ERR_INVALID_PINYIN: return "invalid pinyin (expected ASCII letters, spaces or apostrophes)";
    case PY9_ERR_BUFFER_TOO_SMALL: return "output buffer is too small";
    case PY9_ERR_INTERNAL: return "internal lexicon/index error";
    default: return "unknown error";
    }
}

const char *pinyin9_candidate_kind_name(pinyin9_candidate_kind_t kind) {
    switch (kind) {
    case PY9_CAND_EXACT: return "exact";
    case PY9_CAND_COMPLETION: return "completion";
    case PY9_CAND_FUZZY: return "fuzzy";
    case PY9_CAND_PREDICTION: return "prediction";
    default: return "unknown";
    }
}

int pinyin9_letter_to_digit(char letter) {
    unsigned char c = (unsigned char)letter;
    if (c >= 'A' && c <= 'Z') {
        c = (unsigned char)(c - 'A' + 'a');
    }
    if (c >= 'a' && c <= 'c') return 2;
    if (c >= 'd' && c <= 'f') return 3;
    if (c >= 'g' && c <= 'i') return 4;
    if (c >= 'j' && c <= 'l') return 5;
    if (c >= 'm' && c <= 'o') return 6;
    if (c >= 'p' && c <= 's') return 7;
    if (c >= 't' && c <= 'v') return 8;
    if (c >= 'w' && c <= 'z') return 9;
    return -1;
}

pinyin9_error_t pinyin9_pinyin_to_digits(const char *pinyin, char *out, size_t out_size) {
    size_t count = 0;
    size_t i;
    if (pinyin == NULL || out == NULL) {
        return PY9_ERR_INVALID_ARGUMENT;
    }
    for (i = 0; pinyin[i] != '\0'; ++i) {
        char c = pinyin[i];
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) {
            ++count;
        } else if (c != ' ' && c != '\t' && c != '\n' && c != '\r' && c != '\'') {
            return PY9_ERR_INVALID_PINYIN;
        }
    }
    if (count == 0) {
        return PY9_ERR_INVALID_PINYIN;
    }
    if (out_size == 0 || count >= out_size) {
        if (out_size > 0) {
            out[0] = '\0';
        }
        return PY9_ERR_BUFFER_TOO_SMALL;
    }
    count = 0;
    for (i = 0; pinyin[i] != '\0'; ++i) {
        int digit = pinyin9_letter_to_digit(pinyin[i]);
        if (digit >= 2 && digit <= 9) {
            out[count++] = (char)('0' + digit);
        }
    }
    out[count] = '\0';
    return PY9_OK;
}

void pinyin9_query_options_init(pinyin9_query_options_t *options) {
    if (options == NULL) {
        return;
    }
    options->struct_size = (uint32_t)sizeof(*options);
    options->flags = 0u;
    options->max_candidates = 20;
    options->beam_width = 24;
    options->fuzzy_min_exact = 6;
}
