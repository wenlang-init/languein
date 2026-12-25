#ifndef T26_INTERNAL_H
#define T26_INTERNAL_H

#include "t26.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define T26_MAX_FORM_LETTERS 64
#define T26_ABBREV_PENALTY 2.6
#define T26_COMPLETION_PENALTY_BASE 1.2
#define T26_COMPLETION_PENALTY_LETTER 0.45
#define T26_COMPLETION_PENALTY_SYLLABLE 2.0
#define T26_FUZZY_SCORE_PENALTY 2.5
#define T26_FUZZY_CONFIDENT_EXACT_SCORE (-22.0)
#define T26_FUZZY_VERY_WEAK_SCORE (-26.0)
#define T26_FUZZY_FULL_EXACT_FLOOR (-32.0)
#define T26_FUZZY_MAX_LETTERS 16

typedef struct t26_entry {
    char *text;
    char *pinyin;
    char *code;       /* 全拼紧凑码，如 zhongguo */
    char *initials;   /* 逐音节首字母，如 zg */
    uint8_t text_bytes;
    uint8_t word_chars;
    uint8_t code_len;
    uint8_t syllable_count;
    double weight;
    double base_score;
} t26_entry_t;

typedef struct t26_form {
    char letters[T26_MAX_FORM_LETTERS];
    uint64_t boundary_mask; /* bit k = 第 k 个字母处开始一个新音节（k>0） */
    uint32_t token_id;
    uint8_t length;
    uint8_t abbreviated;
    uint8_t syllable_count;
    double exact_score;
    double completion_rank;
} t26_form_t;

typedef struct t26_node {
    int32_t child[26];
    int32_t exact_start;
    int32_t subtree_start;
    uint16_t exact_count;
    uint16_t subtree_count;
} t26_node_t;

typedef struct t26_user_word {
    char text[T26_TEXT_CAP];
    double boost;
} t26_user_word_t;

typedef struct t26_user_pair {
    char prev[T26_TEXT_CAP];
    char next[T26_TEXT_CAP];
    uint32_t count;
} t26_user_pair_t;

struct t26_engine {
    t26_entry_t *entries;
    size_t entry_count;
    size_t entry_cap;

    t26_form_t *forms;
    size_t form_count;
    size_t form_cap;

    t26_node_t *nodes;
    size_t node_count;
    size_t node_cap;
    int32_t *exact_pool;
    size_t exact_pool_count;
    int32_t *subtree_pool;
    size_t subtree_pool_count;

    t26_user_word_t *user_words;
    size_t user_word_count;
    size_t user_word_cap;
    t26_user_pair_t *user_pairs;
    size_t user_pair_count;
    size_t user_pair_cap;

    char last_word[T26_TEXT_CAP];
};

/* t26_lexicon.c */
int t26_build_lexicon(t26_engine_t *engine);
void t26_free_lexicon(t26_engine_t *engine);
const t26_entry_t *t26_find_best_text(const t26_engine_t *engine, const char *text);

/* t26_engine.c */
void t26_free_user_model(t26_engine_t *engine);

#endif /* T26_INTERNAL_H */
