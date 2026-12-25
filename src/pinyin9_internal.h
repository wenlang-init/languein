#ifndef PY9_INTERNAL_H
#define PY9_INTERNAL_H

#include "pinyin9.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** 词库词条（只读，由引擎实例拥有）。 */
typedef struct py9_entry {
    char *text;          /* UTF-8，NUL 结尾 */
    char *pinyin;        /* 无调小写，音节空格分隔 */
    char *digits;        /* 仅含 2-9 */
    uint8_t text_bytes;  /* 不含 NUL */
    uint8_t word_chars;  /* UTF-8 码点数 */
    uint8_t digit_len;
    double weight;
    double base_score;   /* log(weight + epsilon) */
} py9_entry_t;

/** 数字 Trie 节点。child 下标相对数字 2..9；-1 表示不存在。 */
typedef struct py9_node {
    int32_t child[8];
    int32_t exact_start;
    int32_t subtree_start;
    uint16_t exact_count;
    uint16_t subtree_count;
} py9_node_t;

typedef struct py9_user_word {
    char text[PY9_TEXT_CAP];
    double boost;
} py9_user_word_t;

typedef struct py9_user_pair {
    char prev[PY9_TEXT_CAP];
    char next[PY9_TEXT_CAP];
    uint32_t count;
} py9_user_pair_t;

struct pinyin9 {
    py9_entry_t *entries;
    size_t entry_count;
    size_t entry_cap;

    py9_node_t *nodes;
    size_t node_count;
    size_t node_cap;
    int32_t *exact_pool;
    size_t exact_pool_count;
    int32_t *subtree_pool;
    size_t subtree_pool_count;

    py9_user_word_t *user_words;
    size_t user_word_count;
    size_t user_word_cap;
    py9_user_pair_t *user_pairs;
    size_t user_pair_count;
    size_t user_pair_cap;

    char last_word[PY9_TEXT_CAP];
};

/* pinyin9_lexicon.c */
int py9_build_lexicon(pinyin9_t *engine);
void py9_free_lexicon(pinyin9_t *engine);
const py9_entry_t *py9_find_best_text(const pinyin9_t *engine, const char *text);

/* pinyin9_engine.c */
void py9_free_user_model(pinyin9_t *engine);

#endif /* PY9_INTERNAL_H */
