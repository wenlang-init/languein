#include "pinyin9_internal.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define PY9_DEFAULT_MAX_CANDIDATES 20
#define PY9_DEFAULT_BEAM_WIDTH 24
#define PY9_DEFAULT_FUZZY_MIN_EXACT 6
#define PY9_FUZZY_BEAM_WIDTH 8
#define PY9_COMPLETION_PENALTY_BASE 1.2
#define PY9_COMPLETION_PENALTY_DIGIT 0.6
#define PY9_FUZZY_SCORE_PENALTY 2.5
/* 已有一个高置信精确结果时不必再付出模糊搜索代价。 */
#define PY9_FUZZY_CONFIDENT_EXACT_SCORE (-22.0)
#define PY9_BUILTIN_NEXT_BONUS 2.2
#define PY9_BUILTIN_NEXT_STEP 0.15
#define PY9_UNIGRAM_BOOST_STEP 0.8
#define PY9_UNIGRAM_BOOST_MAX 4.0
#define PY9_UNIGRAM_SCORE_WEIGHT 0.6
#define PY9_BIGRAM_SCORE_WEIGHT 1.2
#define PY9_MAX_USER_WORDS 256u
#define PY9_MAX_USER_BIGRAMS 256u
#define PY9_VEC_MAX 4096u
#define PY9_KNOWN_FLAGS (PY9_QUERY_NO_COMPLETION | PY9_QUERY_NO_FUZZY | \
                         PY9_QUERY_FORCE_FUZZY | PY9_QUERY_NO_PREDICTION)

typedef struct py9_next_rule {
    const char *prev;
    const char *next[4];
} py9_next_rule_t;

/* 内置的轻量下一词规则；用户学习得到的二元计数会叠加在这些规则之上。 */
static const py9_next_rule_t PY9_NEXT_RULES[] = {
    {"你好", {"吗", "世界", "朋友", "谢谢"}},
    {"您好", {"吗", "世界", "朋友", "谢谢"}},
    {"谢谢", {"你", "大家", "支持", "关心"}},
    {"谢谢你", {"的支持", "了", "我们", "大家"}},
    {"再见", {"了", "朋友", "明天见", "珍重"}},
    {"我们", {"一起", "可以", "的", "都"}},
    {"你们", {"好", "的", "可以", "都"}},
    {"他们", {"的", "都", "在", "说"}},
    {"今天", {"天气", "下午", "晚上", "我们"}},
    {"明天", {"见", "天气", "早上", "会"}},
    {"怎么", {"办", "样", "回事", "说"}},
    {"什么", {"时候", "意思", "东西", "事"}},
    {"为什么", {"不", "会", "要", "呢"}},
    {"可以", {"吗", "的", "试试", "一起"}},
    {"一起", {"去", "努力", "加油", "学习"}},
    {"我", {"想", "们", "爱", "的"}},
    {"你", {"好", "们", "在", "的"}},
    {"他", {"们", "的", "说", "在"}},
    {"她", {"的", "们", "说", "在"}},
    {"中国", {"人", "人民", "政府", "的"}},
    {"人工智能", {"技术", "时代", "领域", "的"}},
    {"工作", {"人员", "顺利", "的", "很"}},
    {"学习", {"进步", "方法", "的", "很"}},
    {"晚安", {"好梦", "朋友", "了", "明天见"}},
    {"对不起", {"没关系", "了", "我", "大家"}},
    {"没问题", {"的", "我们", "大家", "了"}},
    {"好的", {"谢谢", "我们", "那", "我"}},
    {"欢迎使用", {"拼音", "九宫格", "智能", "本"}},
    {"拼音", {"输入法", "输入", "学习", "输入引擎"}},
    {"输入法", {"的", "很", "可以", "软件"}},
    {NULL, {NULL, NULL, NULL, NULL}}
};

static const char *const PY9_STARTERS[] = {
    "你好", "谢谢", "中国", "我们", "可以", "今天", "明天", "好的", "没问题", "再见"
};

typedef struct py9_path {
    char text[PY9_TEXT_CAP];
    char pinyin[PY9_PINYIN_CAP];
    double score;
} py9_path_t;

typedef struct py9_cand_vec {
    pinyin9_candidate_t *items;
    size_t count;
    size_t capacity;
    /* 开放寻址去重表：槽值 0 为空，否则存 items 下标 + 1。 */
    int32_t *slots;
    size_t slot_capacity;
} py9_cand_vec_t;

static int py9_kind_tier(pinyin9_candidate_kind_t kind) {
    switch (kind) {
    case PY9_CAND_EXACT:
    case PY9_CAND_PREDICTION:
        return 0;
    case PY9_CAND_COMPLETION:
        return 1;
    case PY9_CAND_FUZZY:
        return 2;
    default:
        return 3;
    }
}

static int py9_compare_candidate_ptrs(const void *left, const void *right) {
    const pinyin9_candidate_t *a = *(const pinyin9_candidate_t *const *)left;
    const pinyin9_candidate_t *b = *(const pinyin9_candidate_t *const *)right;
    if (a->score != b->score) {
        return a->score > b->score ? -1 : 1;
    }
    if (a->kind != b->kind) {
        int tier_a = py9_kind_tier(a->kind);
        int tier_b = py9_kind_tier(b->kind);
        if (tier_a != tier_b) {
            return tier_a < tier_b ? -1 : 1;
        }
    }
    return strcmp(a->text, b->text);
}

static int py9_vec_reserve(py9_cand_vec_t *vec, size_t wanted) {
    pinyin9_candidate_t *grown;
    size_t new_cap;
    if (wanted <= vec->capacity) {
        return 0;
    }
    if (wanted > PY9_VEC_MAX) {
        wanted = PY9_VEC_MAX;
    }
    new_cap = vec->capacity == 0 ? 32u : vec->capacity * 2u;
    while (new_cap < wanted) {
        new_cap *= 2u;
    }
    if (new_cap > PY9_VEC_MAX) {
        new_cap = PY9_VEC_MAX;
    }
    grown = (pinyin9_candidate_t *)realloc(vec->items, new_cap * sizeof(*grown));
    if (grown == NULL) {
        return -1;
    }
    vec->items = grown;
    vec->capacity = new_cap;
    return 0;
}

static uint64_t py9_hash_text(const char *text) {
    uint64_t hash = UINT64_C(1469598103934665603);
    while (*text != '\0') {
        hash ^= (uint64_t)(unsigned char)*text++;
        hash *= UINT64_C(1099511628211);
    }
    return hash;
}

static int py9_vec_rehash(py9_cand_vec_t *vec, size_t new_slot_capacity) {
    int32_t *slots = (int32_t *)calloc(new_slot_capacity, sizeof(*slots));
    size_t i;
    if (slots == NULL) {
        return -1;
    }
    for (i = 0; i < vec->count; ++i) {
        size_t slot = (size_t)py9_hash_text(vec->items[i].text) & (new_slot_capacity - 1u);
        while (slots[slot] != 0) {
            slot = (slot + 1u) & (new_slot_capacity - 1u);
        }
        slots[slot] = (int32_t)(i + 1u);
    }
    free(vec->slots);
    vec->slots = slots;
    vec->slot_capacity = new_slot_capacity;
    return 0;
}

static void py9_vec_clear(py9_cand_vec_t *vec) {
    vec->count = 0u;
    if (vec->slots != NULL) {
        memset(vec->slots, 0, vec->slot_capacity * sizeof(*vec->slots));
    }
}

static void py9_vec_dispose(py9_cand_vec_t *vec) {
    free(vec->items);
    free(vec->slots);
    memset(vec, 0, sizeof(*vec));
}

/** 按 text 去重；同一文本保留排序层级更高或得分更高的版本。 */
static int py9_vec_add(py9_cand_vec_t *vec, const pinyin9_candidate_t *candidate) {
    uint64_t hash = py9_hash_text(candidate->text);
    size_t slot;
    if (vec->slots != NULL) {
        slot = (size_t)hash & (vec->slot_capacity - 1u);
        while (vec->slots[slot] != 0) {
            size_t index = (size_t)(vec->slots[slot] - 1);
            pinyin9_candidate_t *existing = &vec->items[index];
            if (strcmp(existing->text, candidate->text) == 0) {
                int old_tier = py9_kind_tier(existing->kind);
                int new_tier = py9_kind_tier(candidate->kind);
                if (new_tier < old_tier ||
                    (new_tier == old_tier && candidate->score > existing->score)) {
                    *existing = *candidate;
                }
                return 0;
            }
            slot = (slot + 1u) & (vec->slot_capacity - 1u);
        }
    }
    if (vec->count >= PY9_VEC_MAX) {
        return 0;
    }
    if (py9_vec_reserve(vec, vec->count + 1u) != 0) {
        return -1;
    }
    if (vec->slot_capacity == 0u || (vec->count + 1u) * 4u > vec->slot_capacity * 3u) {
        size_t new_slot_capacity = vec->slot_capacity == 0u ? 128u : vec->slot_capacity * 2u;
        if (py9_vec_rehash(vec, new_slot_capacity) != 0) {
            return -1;
        }
    }
    slot = (size_t)hash & (vec->slot_capacity - 1u);
    while (vec->slots[slot] != 0) {
        slot = (slot + 1u) & (vec->slot_capacity - 1u);
    }
    vec->items[vec->count] = *candidate;
    vec->slots[slot] = (int32_t)(vec->count + 1u);
    ++vec->count;
    return 0;
}

static int py9_rule_next_index(const char *prev, const char *candidate) {
    size_t r;
    if (prev == NULL || prev[0] == '\0' || candidate == NULL) {
        return -1;
    }
    for (r = 0; PY9_NEXT_RULES[r].prev != NULL; ++r) {
        int k;
        if (strcmp(PY9_NEXT_RULES[r].prev, prev) != 0) {
            continue;
        }
        for (k = 0; k < 4; ++k) {
            if (PY9_NEXT_RULES[r].next[k] != NULL &&
                strcmp(PY9_NEXT_RULES[r].next[k], candidate) == 0) {
                return k;
            }
        }
        return -1;
    }
    return -1;
}

static double py9_user_word_boost(const pinyin9_t *engine, const char *text) {
    size_t i;
    for (i = 0; i < engine->user_word_count; ++i) {
        if (strcmp(engine->user_words[i].text, text) == 0) {
            return engine->user_words[i].boost;
        }
    }
    return 0.0;
}

static uint32_t py9_user_pair_count(const pinyin9_t *engine, const char *prev, const char *next) {
    size_t i;
    if (prev[0] == '\0') {
        return 0u;
    }
    for (i = 0; i < engine->user_pair_count; ++i) {
        if (strcmp(engine->user_pairs[i].prev, prev) == 0 &&
            strcmp(engine->user_pairs[i].next, next) == 0) {
            return engine->user_pairs[i].count;
        }
    }
    return 0u;
}

static double py9_context_bonus(const pinyin9_t *engine, const char *candidate) {
    double bonus = 0.0;
    int rule_index = py9_rule_next_index(engine->last_word, candidate);
    uint32_t pairs;
    if (rule_index >= 0) {
        bonus += PY9_BUILTIN_NEXT_BONUS - PY9_BUILTIN_NEXT_STEP * (double)rule_index;
    }
    pairs = py9_user_pair_count(engine, engine->last_word, candidate);
    if (pairs > 0u) {
        bonus += PY9_BIGRAM_SCORE_WEIGHT * log1p((double)pairs);
    }
    bonus += PY9_UNIGRAM_SCORE_WEIGHT * py9_user_word_boost(engine, candidate);
    return bonus;
}

void py9_free_user_model(pinyin9_t *engine) {
    if (engine == NULL) {
        return;
    }
    free(engine->user_words);
    free(engine->user_pairs);
    engine->user_words = NULL;
    engine->user_pairs = NULL;
    engine->user_word_count = 0;
    engine->user_word_cap = 0;
    engine->user_pair_count = 0;
    engine->user_pair_cap = 0;
    engine->last_word[0] = '\0';
}

static int py9_append_path(const py9_path_t *source, const py9_entry_t *token, py9_path_t *dest) {
    size_t text_len = strlen(source->text);
    size_t pinyin_len = strlen(source->pinyin);
    size_t token_text_len = token->text_bytes;
    size_t token_pinyin_len = strlen(token->pinyin);
    if (text_len + token_text_len >= PY9_TEXT_CAP) {
        return -1;
    }
    if (pinyin_len + (pinyin_len > 0 ? 1u : 0u) + token_pinyin_len >= PY9_PINYIN_CAP) {
        return -1;
    }
    memcpy(dest->text, source->text, text_len);
    memcpy(dest->text + text_len, token->text, token_text_len + 1u);
    memcpy(dest->pinyin, source->pinyin, pinyin_len);
    if (pinyin_len > 0) {
        dest->pinyin[pinyin_len++] = ' ';
    }
    memcpy(dest->pinyin + pinyin_len, token->pinyin, token_pinyin_len + 1u);
    dest->score = source->score + token->base_score;
    return 0;
}

static void py9_beam_insert(py9_path_t *layer, int *count, int limit, const py9_path_t *candidate) {
    int i;
    int pos;
    for (i = 0; i < *count; ++i) {
        if (strcmp(layer[i].text, candidate->text) == 0) {
            if (candidate->score > layer[i].score) {
                layer[i] = *candidate;
                pos = i;
                while (pos > 0 && layer[pos].score > layer[pos - 1].score) {
                    py9_path_t swap = layer[pos];
                    layer[pos] = layer[pos - 1];
                    layer[pos - 1] = swap;
                    --pos;
                }
            }
            return;
        }
    }
    if (*count < limit) {
        pos = (*count)++;
    } else {
        if (!(candidate->score > layer[limit - 1].score)) {
            return;
        }
        pos = limit - 1;
    }
    layer[pos] = *candidate;
    while (pos > 0 && layer[pos].score > layer[pos - 1].score) {
        py9_path_t swap = layer[pos];
        layer[pos] = layer[pos - 1];
        layer[pos - 1] = swap;
        --pos;
    }
}

static int py9_make_candidate(const py9_path_t *path, const char *digits,
                              pinyin9_candidate_kind_t kind, int distance,
                              double score, pinyin9_candidate_t *out) {
    size_t text_len = strlen(path->text);
    size_t pinyin_len = strlen(path->pinyin);
    size_t digit_len = strlen(digits);
    if (text_len == 0 || text_len >= PY9_TEXT_CAP || pinyin_len >= PY9_PINYIN_CAP ||
        digit_len == 0 || digit_len >= PY9_DIGITS_CAP) {
        return -1;
    }
    memset(out, 0, sizeof(*out));
    memcpy(out->text, path->text, text_len + 1u);
    memcpy(out->pinyin, path->pinyin, pinyin_len + 1u);
    memcpy(out->digits, digits, digit_len + 1u);
    out->kind = kind;
    out->correction_distance = distance;
    out->score = score;
    return 0;
}

/**
 * 在正确性无关的层级上求和（log 概率），长度由 DP 层位置隐含。
 * 尾部补齐只允许出现在最后一个词元：用 subtree 列表枚举可补齐的整词/音节。
 */
static pinyin9_error_t py9_search_core(const pinyin9_t *engine, const char *digits, size_t n,
                                       int beam_limit, bool allow_completion,
                                       py9_cand_vec_t *vec) {
    py9_path_t *layers = NULL;
    int *counts = NULL;
    size_t p;
    pinyin9_error_t result = PY9_ERR_NO_MEMORY;

    layers = (py9_path_t *)calloc((n + 1u) * (size_t)beam_limit, sizeof(*layers));
    counts = (int *)calloc(n + 1u, sizeof(*counts));
    if (layers == NULL || counts == NULL) {
        goto cleanup;
    }
    counts[0] = 1;
    layers[0].score = 0.0;

    for (p = 0; p < n; ++p) {
        py9_path_t *layer_p = layers + p * (size_t)beam_limit;
        int layer_count = counts[p];
        int hyp_index;
        for (hyp_index = 0; hyp_index < layer_count; ++hyp_index) {
            const py9_path_t *hyp = &layer_p[hyp_index];
            int32_t node = 0;
            bool suffix_alive = true;
            size_t q;
            for (q = p; q < n; ++q) {
                int child_index = digits[q] - '2';
                int32_t child;
                const py9_node_t *node_ptr;
                uint16_t e;
                if (child_index < 0 || child_index > 7) {
                    result = PY9_ERR_INTERNAL;
                    goto cleanup;
                }
                child = engine->nodes[node].child[child_index];
                if (child < 0) {
                    suffix_alive = false;
                    break;
                }
                node = child;
                node_ptr = &engine->nodes[node];
                for (e = 0; e < node_ptr->exact_count; ++e) {
                    int32_t id = engine->exact_pool[node_ptr->exact_start + e];
                    const py9_entry_t *token = &engine->entries[id];
                    py9_path_t appended = {0};
                    if (py9_append_path(hyp, token, &appended) != 0) {
                        continue;
                    }
                    if (q + 1u == n) {
                        pinyin9_candidate_t candidate;
                        double score = appended.score + py9_context_bonus(engine, appended.text);
                        if (py9_make_candidate(&appended, digits, PY9_CAND_EXACT, 0, score, &candidate) == 0) {
                            if (py9_vec_add(vec, &candidate) != 0) {
                                goto cleanup;
                            }
                        }
                    } else {
                        py9_path_t *next_layer = layers + (q + 1u) * (size_t)beam_limit;
                        py9_beam_insert(next_layer, &counts[q + 1u], beam_limit, &appended);
                    }
                }
            }
            if (allow_completion && suffix_alive) {
                size_t remaining = n - p;
                const py9_node_t *node_ptr = &engine->nodes[node];
                uint16_t k;
                for (k = 0; k < node_ptr->subtree_count; ++k) {
                    int32_t id = engine->subtree_pool[node_ptr->subtree_start + k];
                    const py9_entry_t *token = &engine->entries[id];
                    py9_path_t appended = {0};
                    char completed_digits[PY9_DIGITS_CAP];
                    size_t missing;
                    double penalty;
                    double score;
                    pinyin9_candidate_t candidate;
                    if ((size_t)token->digit_len <= remaining) {
                        continue;
                    }
                    if (n + ((size_t)token->digit_len - remaining) >= sizeof(completed_digits)) {
                        continue;
                    }
                    if (py9_append_path(hyp, token, &appended) != 0) {
                        continue;
                    }
                    missing = (size_t)token->digit_len - remaining;
                    memcpy(completed_digits, digits, n);
                    memcpy(completed_digits + n, token->digits + remaining, missing);
                    completed_digits[n + missing] = '\0';
                    penalty = PY9_COMPLETION_PENALTY_BASE + PY9_COMPLETION_PENALTY_DIGIT * (double)missing;
                    score = appended.score - penalty + py9_context_bonus(engine, appended.text);
                    if (py9_make_candidate(&appended, completed_digits, PY9_CAND_COMPLETION, 0,
                                           score, &candidate) == 0) {
                        if (py9_vec_add(vec, &candidate) != 0) {
                            goto cleanup;
                        }
                    }
                }
            }
        }
    }
    result = PY9_OK;

cleanup:
    free(layers);
    free(counts);
    return result;
}

static int py9_compare_strings(const void *left, const void *right) {
    const char *a = (const char *)left;
    const char *b = (const char *)right;
    return strcmp(a, b);
}

/** 编辑距离 1 回退：对全部增/删/改邻居做去重后的精确匹配，再统一加罚分。 */
static pinyin9_error_t py9_search_fuzzy(const pinyin9_t *engine, const char *digits, size_t n,
                                        py9_cand_vec_t *vec) {
    const size_t width = PY9_MAX_INPUT_DIGITS + 1u;
    size_t cap = n * 7u + (n > 1u ? n : 0u) + (n < PY9_MAX_INPUT_DIGITS ? (n + 1u) * 8u : 0u);
    char (*variants)[PY9_MAX_INPUT_DIGITS + 1u] = NULL;
    size_t vcount = 0;
    size_t i;
    size_t unique = 0;
    py9_cand_vec_t temp = {0};
    pinyin9_error_t result = PY9_ERR_NO_MEMORY;

    if (cap == 0) {
        return PY9_OK;
    }
    variants = (char (*)[PY9_MAX_INPUT_DIGITS + 1u])malloc(cap * width);
    if (variants == NULL) {
        return PY9_ERR_NO_MEMORY;
    }

    for (i = 0; i < n; ++i) {
        char original = digits[i];
        char replacement;
        for (replacement = '2'; replacement <= '9'; ++replacement) {
            if (replacement == original) {
                continue;
            }
            memcpy(variants[vcount], digits, n + 1u);
            variants[vcount][i] = replacement;
            ++vcount;
        }
    }
    if (n > 1u) {
        for (i = 0; i < n; ++i) {
            memcpy(variants[vcount], digits, i);
            memcpy(variants[vcount] + i, digits + i + 1u, n - i);
            ++vcount;
        }
    }
    if (n < PY9_MAX_INPUT_DIGITS) {
        for (i = 0; i <= n; ++i) {
            char extra;
            for (extra = '2'; extra <= '9'; ++extra) {
                memcpy(variants[vcount], digits, i);
                variants[vcount][i] = extra;
                memcpy(variants[vcount] + i + 1u, digits + i, n - i + 1u);
                ++vcount;
            }
        }
    }
    qsort(variants, vcount, width, py9_compare_strings);
    for (i = 0; i < vcount; ++i) {
        if (unique == 0 || strcmp(variants[i], variants[unique - 1u]) != 0) {
            if (unique != i) {
                memcpy(variants[unique], variants[i], width);
            }
            ++unique;
        }
    }

    for (i = 0; i < unique; ++i) {
        size_t k;
        pinyin9_error_t err;
        py9_vec_clear(&temp);
        err = py9_search_core(engine, variants[i], strlen(variants[i]), PY9_FUZZY_BEAM_WIDTH,
                              false, &temp);
        if (err != PY9_OK) {
            result = err;
            goto cleanup;
        }
        for (k = 0; k < temp.count; ++k) {
            pinyin9_candidate_t candidate = temp.items[k];
            if (candidate.kind != PY9_CAND_EXACT) {
                continue;
            }
            candidate.kind = PY9_CAND_FUZZY;
            candidate.correction_distance = 1;
            candidate.score -= PY9_FUZZY_SCORE_PENALTY;
            if (py9_vec_add(vec, &candidate) != 0) {
                result = PY9_ERR_NO_MEMORY;
                goto cleanup;
            }
        }
    }
    result = PY9_OK;

cleanup:
    py9_vec_dispose(&temp);
    free(variants);
    return result;
}

static int py9_add_prediction(py9_cand_vec_t *vec, const pinyin9_t *engine, const char *text,
                              double score) {
    py9_path_t path;
    pinyin9_candidate_t candidate;
    const py9_entry_t *entry = py9_find_best_text(engine, text);
    if (entry == NULL) {
        return 0;
    }
    memset(&path, 0, sizeof(path));
    memcpy(path.text, entry->text, entry->text_bytes + 1u);
    memcpy(path.pinyin, entry->pinyin, strlen(entry->pinyin) + 1u);
    path.score = entry->base_score;
    if (py9_make_candidate(&path, entry->digits, PY9_CAND_PREDICTION, 0, score, &candidate) != 0) {
        return 0;
    }
    return py9_vec_add(vec, &candidate);
}

static int py9_build_predictions(const pinyin9_t *engine, py9_cand_vec_t *vec) {
    size_t r;
    size_t i;
    int k;
    if (engine->last_word[0] != '\0') {
        for (r = 0; PY9_NEXT_RULES[r].prev != NULL; ++r) {
            if (strcmp(PY9_NEXT_RULES[r].prev, engine->last_word) != 0) {
                continue;
            }
            for (k = 0; k < 4; ++k) {
                if (PY9_NEXT_RULES[r].next[k] != NULL &&
                    py9_add_prediction(vec, engine, PY9_NEXT_RULES[r].next[k],
                                       1000.0 - (double)k * 2.0) != 0) {
                    return -1;
                }
            }
            break;
        }
        for (i = 0; i < engine->user_pair_count; ++i) {
            const py9_user_pair_t *pair = &engine->user_pairs[i];
            if (strcmp(pair->prev, engine->last_word) == 0 &&
                py9_add_prediction(vec, engine, pair->next,
                                   1200.0 + 10.0 * log1p((double)pair->count)) != 0) {
                return -1;
            }
        }
        for (i = 0; i < engine->user_word_count; ++i) {
            if (py9_add_prediction(vec, engine, engine->user_words[i].text,
                                   800.0 + 2.0 * engine->user_words[i].boost) != 0) {
                return -1;
            }
        }
        for (i = 0; i < sizeof(PY9_STARTERS) / sizeof(PY9_STARTERS[0]); ++i) {
            if (py9_add_prediction(vec, engine, PY9_STARTERS[i], 700.0 - (double)i * 2.0) != 0) {
                return -1;
            }
        }
    } else {
        for (i = 0; i < engine->user_word_count; ++i) {
            if (py9_add_prediction(vec, engine, engine->user_words[i].text,
                                   1000.0 + 2.0 * engine->user_words[i].boost) != 0) {
                return -1;
            }
        }
        for (i = 0; i < sizeof(PY9_STARTERS) / sizeof(PY9_STARTERS[0]); ++i) {
            if (py9_add_prediction(vec, engine, PY9_STARTERS[i], 700.0 - (double)i * 2.0) != 0) {
                return -1;
            }
        }
    }
    return 0;
}

static pinyin9_error_t py9_parse_options(const pinyin9_query_options_t *options, uint32_t *flags,
                                         int *max_candidates, int *beam_width, int *fuzzy_min_exact) {
    *flags = 0u;
    *max_candidates = PY9_DEFAULT_MAX_CANDIDATES;
    *beam_width = PY9_DEFAULT_BEAM_WIDTH;
    *fuzzy_min_exact = PY9_DEFAULT_FUZZY_MIN_EXACT;
    if (options == NULL) {
        return PY9_OK;
    }
    if (options->struct_size != 0u &&
        options->struct_size != (uint32_t)sizeof(pinyin9_query_options_t)) {
        return PY9_ERR_INVALID_ARGUMENT;
    }
    if ((options->flags & ~(uint32_t)PY9_KNOWN_FLAGS) != 0u) {
        return PY9_ERR_INVALID_ARGUMENT;
    }
    *flags = options->flags;
    if (options->max_candidates > 0) {
        *max_candidates = options->max_candidates > PY9_MAX_CANDIDATES
                              ? PY9_MAX_CANDIDATES : options->max_candidates;
    }
    if (options->beam_width > 0) {
        *beam_width = options->beam_width;
        if (*beam_width < 4) *beam_width = 4;
        if (*beam_width > 64) *beam_width = 64;
    }
    if (options->fuzzy_min_exact >= 0) {
        *fuzzy_min_exact = options->fuzzy_min_exact;
    }
    return PY9_OK;
}

pinyin9_t *pinyin9_create(void) {
    pinyin9_t *engine = (pinyin9_t *)calloc(1u, sizeof(*engine));
    if (engine == NULL) {
        return NULL;
    }
    if (py9_build_lexicon(engine) != 0) {
        py9_free_user_model(engine);
        free(engine);
        return NULL;
    }
    return engine;
}

void pinyin9_destroy(pinyin9_t *engine) {
    if (engine == NULL) {
        return;
    }
    py9_free_lexicon(engine);
    py9_free_user_model(engine);
    free(engine);
}

pinyin9_error_t pinyin9_query(const pinyin9_t *engine, const char *input,
                              const pinyin9_query_options_t *options,
                              pinyin9_candidates_t *out) {
    char normalized[PY9_MAX_INPUT_DIGITS + 1u];
    size_t n = 0;
    size_t i;
    uint32_t flags;
    int max_candidates;
    int beam_width;
    int fuzzy_min_exact;
    py9_cand_vec_t vec = {0};
    pinyin9_error_t err;
    size_t exact_count;
    size_t i_exact;
    size_t threshold;
    double best_exact_score = -HUGE_VAL;
    const pinyin9_candidate_t **ordered = NULL;
    size_t result_count;

    if (out != NULL) {
        memset(out, 0, sizeof(*out));
    }
    if (engine == NULL || input == NULL || out == NULL) {
        return PY9_ERR_INVALID_ARGUMENT;
    }
    err = py9_parse_options(options, &flags, &max_candidates, &beam_width, &fuzzy_min_exact);
    if (err != PY9_OK) {
        return err;
    }
    for (i = 0; input[i] != '\0'; ++i) {
        char c = input[i];
        if (c >= '2' && c <= '9') {
            if (n >= PY9_MAX_INPUT_DIGITS) {
                return PY9_ERR_INPUT_TOO_LONG;
            }
            normalized[n++] = c;
        } else if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\'') {
            continue;
        } else {
            return PY9_ERR_INVALID_DIGIT;
        }
    }
    normalized[n] = '\0';

    if (n == 0u) {
        if ((flags & PY9_QUERY_NO_PREDICTION) != 0u) {
            return PY9_OK;
        }
        if (py9_build_predictions(engine, &vec) != 0) {
            py9_vec_dispose(&vec);
            return PY9_ERR_NO_MEMORY;
        }
    } else {
        err = py9_search_core(engine, normalized, n, beam_width,
                              (flags & PY9_QUERY_NO_COMPLETION) == 0u, &vec);
        if (err != PY9_OK) {
            py9_vec_dispose(&vec);
            return err;
        }
        exact_count = 0u;
        for (i_exact = 0; i_exact < vec.count; ++i_exact) {
            if (vec.items[i_exact].kind == PY9_CAND_EXACT) {
                ++exact_count;
                if (vec.items[i_exact].score > best_exact_score) {
                    best_exact_score = vec.items[i_exact].score;
                }
            }
        }
        threshold = fuzzy_min_exact <= 0 ? 1u : (size_t)fuzzy_min_exact;
        if ((flags & PY9_QUERY_NO_FUZZY) == 0u &&
            ((flags & PY9_QUERY_FORCE_FUZZY) != 0u ||
             (exact_count < threshold && best_exact_score < PY9_FUZZY_CONFIDENT_EXACT_SCORE))) {
            err = py9_search_fuzzy(engine, normalized, n, &vec);
            if (err != PY9_OK) {
                py9_vec_dispose(&vec);
                return err;
            }
        }
    }

    if (vec.count > 0u) {
        size_t j;
        ordered = (const pinyin9_candidate_t **)malloc(vec.count * sizeof(*ordered));
        if (ordered == NULL) {
            py9_vec_dispose(&vec);
            return PY9_ERR_NO_MEMORY;
        }
        for (j = 0; j < vec.count; ++j) {
            ordered[j] = &vec.items[j];
        }
        /* 只排序指针，避免在 qsort 中搬移近 1KB 的候选结构体。 */
        qsort(ordered, vec.count, sizeof(*ordered), py9_compare_candidate_ptrs);
    }
    result_count = vec.count < (size_t)max_candidates ? vec.count : (size_t)max_candidates;
    if (result_count > 0u) {
        size_t j;
        out->items = (pinyin9_candidate_t *)malloc(result_count * sizeof(*out->items));
        if (out->items == NULL) {
            free(ordered);
            py9_vec_dispose(&vec);
            return PY9_ERR_NO_MEMORY;
        }
        for (j = 0; j < result_count; ++j) {
            memcpy(&out->items[j], ordered[j], sizeof(*out->items));
        }
        out->count = result_count;
        out->capacity = result_count;
    }
    free(ordered);
    py9_vec_dispose(&vec);
    return PY9_OK;
}

pinyin9_error_t pinyin9_predict(const pinyin9_t *engine, pinyin9_candidates_t *out) {
    return pinyin9_query(engine, "", NULL, out);
}

void pinyin9_candidates_free(pinyin9_candidates_t *candidates) {
    if (candidates == NULL) {
        return;
    }
    free(candidates->items);
    memset(candidates, 0, sizeof(*candidates));
}

pinyin9_error_t pinyin9_commit(pinyin9_t *engine, const char *text) {
    size_t len;
    size_t i;
    int word_index = -1;
    int pair_index = -1;
    int has_prev;
    if (engine == NULL || text == NULL) {
        return PY9_ERR_INVALID_ARGUMENT;
    }
    len = strlen(text);
    if (len == 0u || len >= PY9_TEXT_CAP) {
        return PY9_ERR_INVALID_ARGUMENT;
    }
    has_prev = engine->last_word[0] != '\0';

    for (i = 0; i < engine->user_word_count; ++i) {
        if (strcmp(engine->user_words[i].text, text) == 0) {
            word_index = (int)i;
            break;
        }
    }
    if (word_index < 0 && engine->user_word_count == engine->user_word_cap &&
        engine->user_word_cap < PY9_MAX_USER_WORDS) {
        size_t new_cap = engine->user_word_cap == 0 ? 16u : engine->user_word_cap * 2u;
        py9_user_word_t *grown;
        if (new_cap > PY9_MAX_USER_WORDS) {
            new_cap = PY9_MAX_USER_WORDS;
        }
        grown = (py9_user_word_t *)realloc(engine->user_words, new_cap * sizeof(*grown));
        if (grown == NULL) {
            return PY9_ERR_NO_MEMORY;
        }
        engine->user_words = grown;
        engine->user_word_cap = new_cap;
    }
    if (has_prev) {
        for (i = 0; i < engine->user_pair_count; ++i) {
            if (strcmp(engine->user_pairs[i].prev, engine->last_word) == 0 &&
                strcmp(engine->user_pairs[i].next, text) == 0) {
                pair_index = (int)i;
                break;
            }
        }
        if (pair_index < 0 && engine->user_pair_count == engine->user_pair_cap &&
            engine->user_pair_cap < PY9_MAX_USER_BIGRAMS) {
            size_t new_cap = engine->user_pair_cap == 0 ? 16u : engine->user_pair_cap * 2u;
            py9_user_pair_t *grown;
            if (new_cap > PY9_MAX_USER_BIGRAMS) {
                new_cap = PY9_MAX_USER_BIGRAMS;
            }
            grown = (py9_user_pair_t *)realloc(engine->user_pairs, new_cap * sizeof(*grown));
            if (grown == NULL) {
                return PY9_ERR_NO_MEMORY;
            }
            engine->user_pairs = grown;
            engine->user_pair_cap = new_cap;
        }
    }

    if (word_index >= 0) {
        double boosted = engine->user_words[word_index].boost + PY9_UNIGRAM_BOOST_STEP;
        engine->user_words[word_index].boost = boosted > PY9_UNIGRAM_BOOST_MAX
                                                 ? PY9_UNIGRAM_BOOST_MAX : boosted;
    } else if (engine->user_word_count < engine->user_word_cap) {
        py9_user_word_t *word = &engine->user_words[engine->user_word_count++];
        len = strlen(text);
        memcpy(word->text, text, len + 1u);
        word->boost = PY9_UNIGRAM_BOOST_STEP;
    } else if (engine->user_word_count > 0u) {
        size_t min_index = 0;
        for (i = 1; i < engine->user_word_count; ++i) {
            if (engine->user_words[i].boost < engine->user_words[min_index].boost) {
                min_index = i;
            }
        }
        if (engine->user_words[min_index].boost < PY9_UNIGRAM_BOOST_STEP) {
            py9_user_word_t *word = &engine->user_words[min_index];
            memcpy(word->text, text, len + 1u);
            word->boost = PY9_UNIGRAM_BOOST_STEP;
        }
    }

    if (has_prev) {
        if (pair_index >= 0) {
            if (engine->user_pairs[pair_index].count < UINT32_MAX) {
                ++engine->user_pairs[pair_index].count;
            }
        } else if (engine->user_pair_count < engine->user_pair_cap) {
            py9_user_pair_t *pair = &engine->user_pairs[engine->user_pair_count++];
            memcpy(pair->prev, engine->last_word, strlen(engine->last_word) + 1u);
            memcpy(pair->next, text, len + 1u);
            pair->count = 1u;
        } else if (engine->user_pair_count > 0u) {
            size_t min_index = 0;
            for (i = 1; i < engine->user_pair_count; ++i) {
                if (engine->user_pairs[i].count < engine->user_pairs[min_index].count) {
                    min_index = i;
                }
            }
            if (engine->user_pairs[min_index].count <= 1u) {
                py9_user_pair_t *pair = &engine->user_pairs[min_index];
                memcpy(pair->prev, engine->last_word, strlen(engine->last_word) + 1u);
                memcpy(pair->next, text, len + 1u);
                pair->count = 1u;
            }
        }
    }
    memcpy(engine->last_word, text, len + 1u);
    return PY9_OK;
}

pinyin9_error_t pinyin9_reset_context(pinyin9_t *engine) {
    if (engine == NULL) {
        return PY9_ERR_INVALID_ARGUMENT;
    }
    engine->last_word[0] = '\0';
    return PY9_OK;
}

pinyin9_error_t pinyin9_clear_user_model(pinyin9_t *engine) {
    if (engine == NULL) {
        return PY9_ERR_INVALID_ARGUMENT;
    }
    py9_free_user_model(engine);
    return PY9_OK;
}

pinyin9_error_t pinyin9_get_stats(const pinyin9_t *engine, pinyin9_stats_t *out) {
    size_t i;
    if (engine == NULL || out == NULL) {
        return PY9_ERR_INVALID_ARGUMENT;
    }
    memset(out, 0, sizeof(*out));
    out->entries = engine->entry_count;
    out->trie_nodes = engine->node_count;
    for (i = 0; i < engine->entry_count; ++i) {
        if (engine->entries[i].word_chars == 1u) {
            ++out->characters;
        } else {
            ++out->words;
        }
    }
    out->user_words = engine->user_word_count;
    out->user_bigrams = engine->user_pair_count;
    return PY9_OK;
}
